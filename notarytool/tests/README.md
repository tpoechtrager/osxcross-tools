# Tests of notarytool

```sh
tests/run.sh               # builds and runs all tests
tests/run.sh history       # only tests with this text in the name
```

They need Python 3 and OpenSSL 3. `tests/run.sh --help` shows the options and variables.

## The server in place of Apple

No test contacts Apple or Amazon. [`scripts/notary-server.py`](scripts/notary-server.py) takes their place. It is a  
proxy on 127.0.0.1 that answers for their hosts itself, with a certificate of a root of its own:

- `https_proxy` is set to the server, so the program connects to it.
- `SSL_CERT_FILE` is set to its root certificate, so the program accepts it.

The program has no option or variable for another server. It always asks for Apple's host with `https`,  
so a login never goes to another address by mistake, and never without encryption.

Tests use it through [`harness/notary-service.h`](harness/notary-service.h). It also

- sets `https_proxy` to an invalid value for all tests, so that a test without the server ends with an error,
- replaces the clock with one that jumps instead of waiting, and tells the server its time,
- searches the output of each run for the private key and for all secrets that the server saw or gave out.

The server is written from Apple's and Amazon's documentation and shares no code with the program. It checks  
the signature, the claims and the times of each token, and that a request has only the secrets of its host.  
A violation fails the test. The comment at its top lists the answers that a test can choose.

It cannot show how Apple's service really behaves.

The requests of `rcodesign` 0.29.0 (main of August 2026), an independent client, were compared with those of  
`notarytool` in December 2026: `submit` with and without waiting, `wait`, `log` and `history`. `rcodesign` ran  
against this server with an addition for its chunked upload, a form of S3 that the server refuses.
