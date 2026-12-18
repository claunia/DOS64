# cacert: Mozilla's root certificates

The root certificates of Mozilla's CA programme, as curl's mk-ca-bundle.pl extracts them from NSS's certdata.txt into
one PEM file. DOS64 installs it unmodified as `\DOS64\CERTS\CACERT.PEM`, the file `<dos64/tls.h>` checks servers'
certificates against by default, with its licence beside it as `\DOS64\CERTS\LICENSE.TXT`.

| Item         | Value
|--------------|-------
| Package      | curl's CA bundle, Mozilla's certificate data as of 2026-12-03 04:12:02 GMT
| Origin       | https://curl.se/ca/cacert.pem (https://curl.se/docs/caextract.html)
| Copyright    | Mozilla Foundation and the certificate authorities
| Licence      | MPL-2.0, as Mozilla's certdata.txt is: `LICENSE`
| Distribution | With DOS64, unmodified
| Imported     | 2026-12-18
| Certificates | 113
| SHA-256      | `e356a5219f234da64b8589947e3a6f1ed9fc0906358c8d354d804bf3c0ff2f12`, as curl's cacert.pem.sha256 gives it

To update it, take the newest cacert.pem from the origin, check it against its .sha256, and change this file.