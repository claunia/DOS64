// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file agent_tests.cpp
 * @brief Tests of QEMUGA's protocol: requests from a byte stream, carried out through a fake system, and answered.
 */

#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "agent.h"

namespace
{

/** A system of the test's: files in memory, a clock, drives and an interface, programs that print. */
struct Fake
{
    std::string                        sent;
    int64_t                            clock = 1766620800LL * 1000000;  // 2025-12-25 00:00:00 UTC.
    int                                power = -1;
    std::map<std::string, std::string> files;

    struct Open
    {
        std::string path;
        size_t      position;
        unsigned    flags;
    };

    std::map<int64_t, Open>  open;
    int64_t                  next = 5;
    std::vector<std::string> commands;
    std::string              last_input;
    std::string              last_environment;

    static Fake *of(void *c) { return static_cast<Fake *>(c); }

    static void send(void *c, const void *data, size_t length)
    { of(c)->sent.append(static_cast<const char *>(data), length); }

    static void version(void *, char *text, size_t size) { snprintf(text, size, "0.1.0"); }

    static void host_name(void *, char *text, size_t size) { snprintf(text, size, "DOSBOX"); }

    static int64_t utc(void *c) { return of(c)->clock; }

    static int64_t set_utc(void *c, int64_t us)
    {
        of(c)->clock = us;
        return 0;
    }

    static void time_zone(void *, char *abbreviation, size_t size, int32_t *offset)
    {
        snprintf(abbreviation, size, "CET");
        *offset = 3600;
    }

    static void power_(void *c, int mode) { of(c)->power = mode; }

    static int64_t open_(void *c, const char *path, unsigned flags)
    {
        Fake *f = of(c);

        if(!f->files.count(path))
        {
            if(!(flags & QGA_OPEN_CREATE)) return -2;

            f->files[path] = "";
        }

        if(flags & QGA_OPEN_TRUNCATE) f->files[path].clear();

        f->open[f->next] = {path, 0, flags};
        return f->next++;
    }

    static int64_t read(void *c, int64_t h, void *buffer, size_t length)
    {
        Fake *f = of(c);
        auto  o = f->open.find(h);

        if(o == f->open.end()) return -6;

        std::string &data = f->files[o->second.path];
        size_t       n    = o->second.position < data.size() ? data.size() - o->second.position : 0;

        if(n > length) n = length;

        std::memcpy(buffer, data.data() + o->second.position, n);
        o->second.position += n;
        return (int64_t)n;
    }

    static int64_t write(void *c, int64_t h, const void *buffer, size_t length)
    {
        Fake *f = of(c);
        auto  o = f->open.find(h);

        if(o == f->open.end() || !(o->second.flags & QGA_OPEN_WRITE)) return -5;

        std::string &data = f->files[o->second.path];

        if(data.size() < o->second.position + length) data.resize(o->second.position + length);

        std::memcpy(&data[o->second.position], buffer, length);
        o->second.position += length;
        return (int64_t)length;
    }

    static int64_t seek(void *c, int64_t h, int64_t offset, int whence)
    {
        Fake *f = of(c);
        auto  o = f->open.find(h);

        if(o == f->open.end()) return -6;

        int64_t base = whence == 0   ? 0
                       : whence == 1 ? (int64_t)o->second.position
                                     : (int64_t)f->files[o->second.path].size();

        if(base + offset < 0) return -25;

        o->second.position = (size_t)(base + offset);
        return (int64_t)o->second.position;
    }

    static int64_t flush(void *, int64_t) { return 0; }

    static int64_t close(void *c, int64_t h) { return of(c)->open.erase(h) ? 0 : -6; }

    static bool drive(void *, unsigned d, qga_drive *info)
    {
        if(d != 2 && d != 3) return false;

        snprintf(info->filesystem, sizeof(info->filesystem), d == 2 ? "FAT32" : "ISO9660");
        info->total = d == 2 ? 1000000 : 600000;
        info->free  = d == 2 ? 250000 : 0;
        return true;
    }

    static bool interface(void *, unsigned i, qga_interface *info)
    {
        if(i) return false;

        snprintf(info->name, sizeof(info->name), "eth0");
        const uint8_t mac[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
        std::memcpy(info->mac, mac, 6);
        info->address    = 0x0A00020F;
        info->netmask    = 0xFFFFFF00;
        info->rx_bytes   = 1000;
        info->rx_packets = 10;
        info->tx_bytes   = 500;
        info->tx_packets = 5;
        return true;
    }

    static int64_t exec(void *c, qga_exec *e)
    {
        Fake *f = of(c);

        f->commands.push_back(e->command);
        f->last_input = e->input ? std::string((const char *)e->input, e->input_length) : "";
        f->last_environment.clear();

        for(const char *s = e->environment; s && *s; s += std::strlen(s) + 1)
            f->last_environment += std::string(s) + ";";

        if(std::string(e->command).rfind("MISSING", 0) == 0) return -2;

        if(e->capture_out)
        {
            const char *text = e->merge ? "out\r\nerr\r\n" : "out\r\n";
            e->out_length    = std::strlen(text);
            std::memcpy(e->out, text, e->out_length);
        }

        if(e->capture_err)
        {
            e->err_length = 5;
            std::memcpy(e->err, "err\r\n", 5);
        }

        e->exit_code = 3;
        return 0;
    }

    qga_system system{this, send,  version, host_name, utc,   set_utc, time_zone, power_, open_,
                      read, write, seek,    flush,     close, drive,   interface, exec};
};

class AgentTest : public ::testing::Test
{
protected:
    Fake                 fake;
    std::unique_ptr<qga> agent = std::make_unique<qga>();

    void SetUp() override { qga_init(agent.get(), &fake.system); }

    /** Sends @p request and returns what the agent answered. */
    std::string ask(const std::string &request)
    {
        fake.sent.clear();
        qga_receive(agent.get(), (const uint8_t *)request.data(), request.size());
        return fake.sent;
    }

    /** The integer the answer returns. */
    int64_t returned_integer(const std::string &answer)
    {
        auto at = answer.find("\"return\":");

        return at == std::string::npos ? -1 : std::stoll(answer.substr(at + 9));
    }
};

}  // namespace

TEST_F(AgentTest, AnswersGuestPing)
{
    EXPECT_EQ(ask(R"({"execute":"guest-ping"})"
                  "\n"),
              "{\"return\":{}}\n");
}

TEST_F(AgentTest, EchoesTheRequestsId)
{ EXPECT_EQ(ask(R"({"execute":"guest-ping","id":["x",1]})"), "{\"return\":{},\"id\":[\"x\",1]}\n"); }

TEST_F(AgentTest, GuestSyncReturnsItsId)
{ EXPECT_EQ(ask(R"({"execute":"guest-sync","arguments":{"id":987654321}})"), "{\"return\":987654321}\n"); }

TEST_F(AgentTest, GuestSyncDelimitedStartsWithFF)
{ EXPECT_EQ(ask("\xFF{\"execute\":\"guest-sync-delimited\",\"arguments\":{\"id\":42}}"), "\xFF{\"return\":42}\n"); }

TEST_F(AgentTest, FFThrowsAwayAPartialRequest)
{ EXPECT_EQ(ask("{\"execute\":\"guest-pi\xFF{\"execute\":\"guest-ping\"}"), "{\"return\":{}}\n"); }

TEST_F(AgentTest, RequestsMaySpanReadsAndLinesAndFollowEachOther)
{
    EXPECT_EQ(ask("{\"execute\":"), "");
    EXPECT_EQ(ask("\n \"guest-ping\"}{\"execute\": \"guest-sync\", \"arguments\": {\"id\": 1}}"),
              "{\"return\":{}}\n{\"return\":1}\n");
}

TEST_F(AgentTest, BracesInStringsDoNotEndTheRequest)
{ EXPECT_EQ(ask(R"({"execute":"guest-ping","id":"}{\"}"})"), "{\"return\":{},\"id\":\"}{\\\"}\"}\n"); }

TEST_F(AgentTest, RefusesUnknownAndDisabledCommands)
{
    EXPECT_EQ(ask(R"({"execute":"guest-frobnicate"})"),
              "{\"error\":{\"class\":\"CommandNotFound\",\"desc\":\"The command guest-frobnicate has not been "
              "found\"}}\n");
    EXPECT_EQ(ask(R"({"execute":"guest-get-vcpus","id":7})"),
              "{\"error\":{\"class\":\"CommandNotFound\",\"desc\":\"Command guest-get-vcpus has been disabled\"},"
              "\"id\":7}\n");
}

TEST_F(AgentTest, RefusesWhatIsNotARequest)
{
    EXPECT_NE(ask("{\"execute\":}").find("JSON parse error"), std::string::npos);
    EXPECT_NE(ask("[1,2]").find("QMP input must be a JSON object"), std::string::npos);
    EXPECT_NE(ask("{\"arguments\":{}}").find("lacks member 'execute'"), std::string::npos);
    EXPECT_NE(ask("{\"execute\":1}").find("'execute' must be a string"), std::string::npos);
    EXPECT_NE(ask("{\"execute\":\"guest-ping\",\"arguments\":[]}").find("must be an object"), std::string::npos);
    EXPECT_NE(ask("hello\n").find("JSON parse error"), std::string::npos);
    EXPECT_EQ(ask("{\"execute\":\"guest-ping\"}"), "{\"return\":{}}\n");
}

TEST_F(AgentTest, ChecksArguments)
{
    EXPECT_NE(ask(R"({"execute":"guest-sync"})").find("Parameter 'id' is missing"), std::string::npos);
    EXPECT_NE(ask(R"({"execute":"guest-sync","arguments":{"id":"1"}})").find("expected: integer"), std::string::npos);
}

TEST_F(AgentTest, GuestInfoListsTheCommands)
{
    std::string a = ask(R"({"execute":"guest-info"})");

    EXPECT_EQ(a.rfind("{\"return\":{\"version\":\"0.1.0\",\"supported_commands\":[", 0), 0u);
    EXPECT_NE(a.find("{\"enabled\":true,\"name\":\"guest-ping\",\"success-response\":true}"), std::string::npos);
    EXPECT_NE(a.find("{\"enabled\":true,\"name\":\"guest-shutdown\",\"success-response\":false}"), std::string::npos);
    EXPECT_NE(a.find("{\"enabled\":false,\"name\":\"guest-get-load\",\"success-response\":true}"), std::string::npos);
}

TEST_F(AgentTest, TellsTheSystem)
{
    EXPECT_EQ(ask(R"({"execute":"guest-get-host-name"})"), "{\"return\":{\"host-name\":\"DOSBOX\"}}\n");
    EXPECT_EQ(ask(R"({"execute":"guest-get-timezone"})"), "{\"return\":{\"zone\":\"CET\",\"offset\":3600}}\n");
    EXPECT_EQ(ask(R"({"execute":"guest-get-users"})"), "{\"return\":[]}\n");
    EXPECT_EQ(ask(R"({"execute":"guest-fsfreeze-status"})"), "{\"return\":\"thawed\"}\n");
    EXPECT_EQ(ask(R"({"execute":"guest-get-osinfo"})"),
              "{\"return\":{\"kernel-release\":\"0.1.0\",\"kernel-version\":\"DOS64 0.1.0\",\"machine\":\"x86_64\","
              "\"id\":\"dos64\",\"name\":\"DOS64\",\"pretty-name\":\"DOS64 0.1.0\",\"version\":\"0.1.0\","
              "\"version-id\":\"0.1.0\"}}\n");
}

TEST_F(AgentTest, GetsAndSetsTheTimeInNanoseconds)
{
    EXPECT_EQ(returned_integer(ask(R"({"execute":"guest-get-time"})")), 1766620800LL * 1000000000);
    EXPECT_EQ(ask(R"({"execute":"guest-set-time","arguments":{"time":1800000000123456789}})"), "{\"return\":{}}\n");
    EXPECT_EQ(fake.clock, 1800000000123456LL);
    EXPECT_NE(ask(R"({"execute":"guest-set-time"})").find("not currently supported"), std::string::npos);
    EXPECT_NE(ask(R"({"execute":"guest-set-time","arguments":{"time":5}})").find("Invalid parameter 'time'"),
              std::string::npos);
}

TEST_F(AgentTest, ShutdownHasNoAnswerAndHappensAfterwards)
{
    EXPECT_EQ(ask(R"({"execute":"guest-shutdown"})"), "");
    EXPECT_EQ(fake.power, QGA_POWER_OFF);
    EXPECT_EQ(ask(R"({"execute":"guest-shutdown","arguments":{"mode":"reboot"}})"), "");
    EXPECT_EQ(fake.power, QGA_REBOOT);
    fake.power = -1;
    EXPECT_NE(ask(R"({"execute":"guest-shutdown","arguments":{"mode":"sleep"}})").find("expects 'halt'"),
              std::string::npos);
    EXPECT_EQ(fake.power, -1);
}

TEST_F(AgentTest, FileRoundTrip)
{
    int64_t h = returned_integer(ask(R"({"execute":"guest-file-open","arguments":{"path":"C:\\T.TXT","mode":"w+"}})"));

    ASSERT_GE(h, 1000);

    std::string handle = std::to_string(h);

    EXPECT_EQ(ask("{\"execute\":\"guest-file-write\",\"arguments\":{\"handle\":" + handle +
                  ",\"buf-b64\":\"aGVsbG8gd29ybGQ=\"}}"),
              "{\"return\":{\"count\":11,\"eof\":false}}\n");
    EXPECT_EQ(fake.files["C:\\T.TXT"], "hello world");
    EXPECT_EQ(ask("{\"execute\":\"guest-file-seek\",\"arguments\":{\"handle\":" + handle +
                  ",\"offset\":6,\"whence\":\"set\"}}"),
              "{\"return\":{\"position\":6,\"eof\":false}}\n");
    EXPECT_EQ(ask("{\"execute\":\"guest-file-read\",\"arguments\":{\"handle\":" + handle + ",\"count\":100}}"),
              "{\"return\":{\"count\":5,\"buf-b64\":\"d29ybGQ=\",\"eof\":true}}\n");
    EXPECT_EQ(
        ask("{\"execute\":\"guest-file-seek\",\"arguments\":{\"handle\":" + handle + ",\"offset\":-5,\"whence\":2}}"),
        "{\"return\":{\"position\":6,\"eof\":false}}\n");
    EXPECT_EQ(ask("{\"execute\":\"guest-file-flush\",\"arguments\":{\"handle\":" + handle + "}}"), "{\"return\":{}}\n");
    EXPECT_EQ(ask("{\"execute\":\"guest-file-close\",\"arguments\":{\"handle\":" + handle + "}}"), "{\"return\":{}}\n");
    EXPECT_NE(
        ask("{\"execute\":\"guest-file-close\",\"arguments\":{\"handle\":" + handle + "}}").find("has not been found"),
        std::string::npos);
    EXPECT_TRUE(fake.open.empty());
}

TEST_F(AgentTest, FileModesAndErrors)
{
    fake.files["A.TXT"] = "abc";

    EXPECT_NE(ask(R"({"execute":"guest-file-open","arguments":{"path":"NONE.TXT"}})").find("file not found"),
              std::string::npos);
    EXPECT_NE(ask(R"({"execute":"guest-file-open","arguments":{"path":"A.TXT","mode":"x"}})")
                  .find("invalid file open mode 'x'"),
              std::string::npos);

    int64_t h = returned_integer(ask(R"({"execute":"guest-file-open","arguments":{"path":"A.TXT","mode":"ab"}})"));

    ask("{\"execute\":\"guest-file-write\",\"arguments\":{\"handle\":" + std::to_string(h) + ",\"buf-b64\":\"ZGVm\"}}");
    EXPECT_EQ(fake.files["A.TXT"], "abcdef");

    EXPECT_NE(ask("{\"execute\":\"guest-file-write\",\"arguments\":{\"handle\":" + std::to_string(h) +
                  ",\"buf-b64\":\"ZGVm\",\"count\":4}}")
                  .find("invalid for argument count"),
              std::string::npos);
    EXPECT_NE(ask("{\"execute\":\"guest-file-write\",\"arguments\":{\"handle\":" + std::to_string(h) +
                  ",\"buf-b64\":\"!!\"}}")
                  .find("Invalid base64"),
              std::string::npos);
    EXPECT_NE(
        ask("{\"execute\":\"guest-file-read\",\"arguments\":{\"handle\":" + std::to_string(h) + ",\"count\":99999999}}")
            .find("invalid for argument count"),
        std::string::npos);
    EXPECT_NE(ask("{\"execute\":\"guest-file-seek\",\"arguments\":{\"handle\":" + std::to_string(h) +
                  ",\"offset\":0,\"whence\":7}}")
                  .find("invalid whence code 7"),
              std::string::npos);

    qga_close_all(agent.get());
    EXPECT_TRUE(fake.open.empty());
}

TEST_F(AgentTest, ListsTheDrives)
{
    EXPECT_EQ(ask(R"({"execute":"guest-get-fsinfo"})"),
              "{\"return\":[{\"name\":\"C:\",\"mountpoint\":\"C:\\\\\",\"type\":\"FAT32\",\"used-bytes\":750000,"
              "\"total-bytes\":1000000,\"disk\":[]},{\"name\":\"D:\",\"mountpoint\":\"D:\\\\\",\"type\":\"ISO9660\","
              "\"used-bytes\":600000,\"total-bytes\":600000,\"disk\":[]}]}\n");
}

TEST_F(AgentTest, ListsTheNetworkInterfaces)
{
    EXPECT_EQ(ask(R"({"execute":"guest-network-get-interfaces"})"),
              "{\"return\":[{\"name\":\"eth0\",\"hardware-address\":\"52:54:00:12:34:56\",\"ip-addresses\":[{"
              "\"ip-address-type\":\"ipv4\",\"ip-address\":\"10.0.2.15\",\"prefix\":24}],\"statistics\":{"
              "\"rx-bytes\":1000,\"rx-packets\":10,\"rx-errs\":0,\"rx-dropped\":0,\"tx-bytes\":500,\"tx-packets\":5,"
              "\"tx-errs\":0,\"tx-dropped\":0}}]}\n");
}

TEST_F(AgentTest, ExecRunsAfterItsAnswerAndKeepsItsOutput)
{
    std::string a = ask(R"({"execute":"guest-exec","arguments":{"path":"MEM","arg":["/C","a b"],"capture-output":true,)"
                        R"("input-data":"aW4=","env":["A=1","B=2"]}})");

    EXPECT_EQ(a, "{\"return\":{\"pid\":1}}\n");
    ASSERT_EQ(fake.commands.size(), 1u);
    EXPECT_EQ(fake.commands[0], "MEM /C \"a b\"");
    EXPECT_EQ(fake.last_input, "in");
    EXPECT_EQ(fake.last_environment, "A=1;B=2;");
    EXPECT_EQ(ask(R"({"execute":"guest-exec-status","arguments":{"pid":1}})"),
              "{\"return\":{\"exited\":true,\"exitcode\":3,\"out-data\":\"b3V0DQo=\",\"err-data\":\"ZXJyDQo=\"}}\n");
    EXPECT_NE(ask(R"({"execute":"guest-exec-status","arguments":{"pid":1}})").find("Invalid parameter 'pid'"),
              std::string::npos);
}

TEST_F(AgentTest, ExecCaptureModes)
{
    ask(R"({"execute":"guest-exec","arguments":{"path":"VER"}})");
    EXPECT_EQ(ask(R"({"execute":"guest-exec-status","arguments":{"pid":1}})"),
              "{\"return\":{\"exited\":true,\"exitcode\":3}}\n");

    ask(R"({"execute":"guest-exec","arguments":{"path":"VER","capture-output":"merged"}})");
    EXPECT_EQ(ask(R"({"execute":"guest-exec-status","arguments":{"pid":2}})"),
              "{\"return\":{\"exited\":true,\"exitcode\":3,\"out-data\":\"b3V0DQplcnINCg==\"}}\n");

    ask(R"({"execute":"guest-exec","arguments":{"path":"MISSING"}})");
    EXPECT_EQ(ask(R"({"execute":"guest-exec-status","arguments":{"pid":3}})"),
              "{\"return\":{\"exited\":true,\"exitcode\":1}}\n");

    EXPECT_NE(ask(R"({"execute":"guest-exec","arguments":{"path":"VER","capture-output":"both"}})")
                  .find("Invalid parameter 'capture-output'"),
              std::string::npos);
}

TEST_F(AgentTest, ExecRefusesWhenTooManyStatusesWait)
{
    for(int i = 0; i < QGA_EXECS; i++) ask(R"({"execute":"guest-exec","arguments":{"path":"VER"}})");

    EXPECT_NE(ask(R"({"execute":"guest-exec","arguments":{"path":"VER"}})").find("too many programs"),
              std::string::npos);
}