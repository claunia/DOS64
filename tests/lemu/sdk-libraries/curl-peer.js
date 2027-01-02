// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of DOS64.
// Copyright (c) 2027 Natalia Portillo.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful, but
// WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
// General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.
//
// The host that libcurl's test and CURL.EXE talk to: node curl-peer.js ports-file certificates-directory.
// It serves HTTP, HTTPS with HTTP/2, and FTP with explicit TLS, all on 127.0.0.1, with a certificate
// for dos64test.local signed by a test CA it makes with openssl. An FTP client's active mode, which QEMU's user
// network cannot reach, is connected to through a port that QEMU forwards to the guest's port 7001. It writes
// "http-port https-port ftp-port fingerprint forwarded-port" to the file, and runs until killed.

"use strict";

const crypto = require("crypto");
const { execFileSync } = require("child_process");
const fs = require("fs");
const http = require("http");
const http2 = require("http2");
const net = require("net");
const path = require("path");
const tls = require("tls");
const zlib = require("zlib");

const [portsFile, directory] = process.argv.slice(2);
let forwarded;

function openssl(...args)
{
    execFileSync("openssl", args, { cwd: directory, stdio: "ignore" });
}

// A fixed window: the guest reads QEMU's clock, which is UTC, as its time zone's, so a certificate made just now
// would not be valid there yet.
const window = ["-not_before", "20200101000000Z", "-not_after", "20460101000000Z"];

function certificates()
{
    fs.mkdirSync(directory, { recursive: true });

    if(!fs.existsSync(path.join(directory, "server.pem")))
    {
        openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=DOS64 test CA",
                "-keyout", "testca.key", "-out", "testca.pem", ...window);
        openssl("req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-subj",
                "/CN=dos64test.local", "-keyout", "server.key", "-out", "server.csr");
        fs.writeFileSync(path.join(directory, "server.ext"),
                         "subjectAltName=DNS:dos64test.local\nextendedKeyUsage=serverAuth\n");
        openssl("x509", "-req", "-in", "server.csr", "-CA", "testca.pem", "-CAkey", "testca.key", "-CAcreateserial",
                "-extfile", "server.ext", "-out", "server.pem", ...window);
    }

    return { key: fs.readFileSync(path.join(directory, "server.key")),
             cert: fs.readFileSync(path.join(directory, "server.pem")) };
}

// The bytes every download checks: byte i is the low byte of i * 7 + i / 251.
function pattern(length)
{
    const data = Buffer.alloc(length);

    for(let i = 0; i < length; i++) data[i] = (i * 7 + Math.floor(i / 251)) & 0xFF;

    return data;
}

const big = pattern(3000000);
const text = Buffer.from("Hello from the host.\r\n".repeat(500));
const encoders = { gzip: zlib.gzipSync, br: zlib.brotliCompressSync, zstd: zlib.zstdCompressSync };

function respond(request, response)
{
    const url = new URL(request.url, "http://host");
    const pieces = [];

    request.on("data", (piece) => pieces.push(piece));
    request.on("end", () => {
        const body = Buffer.concat(pieces);

        if(url.pathname === "/hello")
        {
            response.writeHead(200, { "content-type": "text/plain", "set-cookie": "taken=yes; Path=/" });
            response.end(text);
        }
        else if(url.pathname === "/big")
        {
            response.writeHead(200, { "content-type": "application/octet-stream", "content-length": big.length });
            response.end(big);
        }
        else if(url.pathname === "/echo")
        {
            response.writeHead(200, { "x-method": request.method, "x-cookie": request.headers.cookie || "none",
                                      "x-agent": request.headers["user-agent"] || "none" });
            response.end(body);
        }
        else if(url.pathname === "/redirect")
        {
            response.writeHead(302, { location: "/hello" });
            response.end();
        }
        else if(url.pathname === "/auth")
        {
            const expected = "Basic " + Buffer.from("dos64:secret").toString("base64");

            response.writeHead(request.headers.authorization === expected ? 200 : 401,
                               { "www-authenticate": "Basic realm=\"test\"" });
            response.end();
        }
        else if(encoders[url.pathname.slice(1)])
        {
            const encoding = url.pathname.slice(1);

            response.writeHead(200, { "content-encoding": encoding });
            response.end(encoders[encoding](text));
        }
        else
        {
            response.writeHead(404);
            response.end("nothing here\n");
        }
    });
}

// One FTP session, over the files in `files`.
function ftp(socket, files, credentials)
{
    let control = socket;
    let directory = "/";
    let protect = false;
    let passive = null;
    let active = null;
    let buffered = "";

    const reply = (line) => control.write(line + "\r\n");
    const full = (name) => path.posix.resolve(directory, name);
    const secure = (data) => protect ? new tls.TLSSocket(data, { isServer: true, ...credentials }) : data;

    // The data connection: the one the client made to the passive port, or one made to its active port.
    const transfer = (use) => {
        const done = (data) => {
            data.on("error", () => reply("426 Transfer failed"));
            reply("150 Here it comes");
            use(secure(data));
        };

        if(passive) passive.then(done);
        else if(active)
        {
            const called = net.connect(Number(forwarded), "127.0.0.1");

            called.once("connect", () => done(called));
        }
        else
            reply("425 No data connection");

        passive = active = null;
    };

    const listen = (answer) => {
        const server = net.createServer();

        passive = new Promise((resolve) => server.once("connection", (data) => {
            server.close();
            resolve(data);
        }));
        server.listen(0, "127.0.0.1", () => answer(server.address().port));
    };

    const send = (data) => transfer((connection) => {
        connection.end(data, () => reply("226 Done"));
    });

    const command = (line) => {
        const space = line.indexOf(" ");
        const name = (space < 0 ? line : line.slice(0, space)).toUpperCase();
        const argument = space < 0 ? "" : line.slice(space + 1);

        switch(name)
        {
            case "USER": reply("331 Password, please"); break;
            case "PASS": reply(argument === "secret" ? "230 Welcome" : "530 No"); break;
            case "PWD": reply(`257 "${directory}"`); break;
            case "CWD": directory = full(argument); reply("250 There"); break;
            case "TYPE": reply("200 Set"); break;
            case "PBSZ": reply("200 Set"); break;
            case "PROT": protect = argument === "P"; reply("200 Set"); break;
            case "EPSV": listen((port) => reply(`229 Extended passive (|||${port}|)`)); break;
            case "PASV":
                listen((port) => reply(`227 Passive (127,0,0,1,${port >> 8},${port & 0xFF})`));
                break;
            case "EPRT":
            case "PORT": active = argument; reply("200 Will call"); break;
            case "SIZE":
                if(files.has(full(argument))) reply(`213 ${files.get(full(argument)).length}`);
                else reply("550 No such file");
                break;
            case "RETR":
                if(files.has(full(argument))) send(files.get(full(argument)));
                else reply("550 No such file");
                break;
            case "NLST": send([...files.keys()].map((file) => path.posix.basename(file) + "\r\n").join("")); break;
            case "STOR": {
                const target = full(argument);

                transfer((connection) => {
                    const pieces = [];

                    connection.on("data", (piece) => pieces.push(piece));
                    connection.on("end", () => {
                        files.set(target, Buffer.concat(pieces));
                        connection.end();
                        reply("226 Stored");
                    });
                });
                break;
            }
            case "QUIT": reply("221 Bye"); control.end(); break;
            case "AUTH":
                reply("234 Go ahead");
                control.removeAllListeners("data");
                control = new tls.TLSSocket(control, { isServer: true, ...credentials });
                control.on("data", receive);
                control.on("error", () => { });
                break;
            default: reply("502 Not here");
        }
    };

    function receive(piece)
    {
        buffered += piece.toString("latin1");

        for(let end = buffered.indexOf("\r\n"); end >= 0; end = buffered.indexOf("\r\n"))
        {
            const line = buffered.slice(0, end);

            buffered = buffered.slice(end + 2);
            command(line);
        }
    }

    socket.on("data", receive);
    socket.on("error", () => { });
    reply("220 DOS64 test FTP server");
}

function listening(server)
{
    return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server.address().port)));
}

async function main()
{
    const credentials = certificates();
    const files = new Map([["/HELLO.TXT", text], ["/BIG.BIN", big]]);
    // What a download of /big is compared with on DOS64.
    fs.writeFileSync(path.join(directory, "big.bin"), big);

    const httpPort = await listening(http.createServer(respond));
    const httpsPort = await listening(http2.createSecureServer({ allowHTTP1: true, ...credentials }, respond));
    const ftpPort = await listening(net.createServer((socket) => ftp(socket, files, credentials)));
    const fingerprint = new crypto.X509Certificate(credentials.cert).fingerprint256.replace(/:/g, "");
    const free = net.createServer();

    // A port that is free now, for QEMU to forward to the guest.
    forwarded = await listening(free);
    free.close();

    fs.writeFileSync(portsFile, `${httpPort} ${httpsPort} ${ftpPort} ${fingerprint} ${forwarded}\n`);
}

main();