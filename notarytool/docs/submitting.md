# Apple's notary service

> [!WARNING]
> These commands follow [Apple's documentation](https://developer.apple.com/documentation/notaryapi) and were  
> tested with a server of our own. **They were never tried with Apple's service.**

- [The key](#the-key)
- [Looking at submissions](#looking-at-submissions)
- [Waiting](#waiting)
- [The log](#the-log)
- [Options](#options)
- [Problems](#problems)

## The key

The commands need a key of the App Store Connect API. An account of the Apple Developer Program can make one at  
[App Store Connect](https://appstoreconnect.apple.com/access/integrations/api):

| Key of | Options |
|---|---|
| a team | `--key <file>`, `--key-id <id>` and `--issuer <uuid>` |
| a person | `--key <file>` and `--key-id <id>` |

The file is the one that Apple offers for download once, `AuthKey_<id>.p8`. Let only yourself read it:

```sh
chmod 600 AuthKey_2X9R4HXF34.p8
```

Instead of the options, you can set these variables (extension). They count only if none of the three options is used.

| Variable | Option |
|---|---|
| `OSXCROSS_TOOLS_NOTARYTOOL_KEY_FILE=<path>` | `--key` |
| `OSXCROSS_TOOLS_NOTARYTOOL_KEY_ID=<id>` | `--key-id` |
| `OSXCROSS_TOOLS_NOTARYTOOL_ISSUER=<uuid>` | `--issuer` |

The program never prints the key or what it signs with it, also not with `--verbose`.

An Apple ID with a password and the profiles of a keychain do not work here. The program says so.

## Looking at submissions

```sh
notarytool history --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer <uuid>
notarytool info <submission-id> --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer <uuid>
```

`history` lists the last 100 submissions of the team. `info` shows one of them:

```text
Successfully received submission info
  createdDate: 2022-06-08T01:38:09.498Z
  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041
  name: OvernightTextEditor_11.6.8.zip
  status: Accepted
```

## Waiting

```sh
notarytool wait <submission-id> --timeout 30m --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer <uuid>
```

`wait` asks for the status every 5 to 30 seconds until Apple has processed the submission. It goes on after failures  
of the network or of Apple's service, but ends after ten in a row.

`--timeout <number>[s|m|h]` stops the waiting. Apple goes on with the submission, so you can call `wait` again.

## The log

```sh
notarytool log <submission-id> [<file>] --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer <uuid>
```

Apple's log is JSON. Its list `issues` has the reasons if the submission was not accepted, and may have warnings if it was.  
Without a file name, `log` prints it. `check` finds many of these [problems](check.md#rules) before you submit.

## Options

| Option | What it does |
|---|---|
| `-k`, `--key <file>` | The private key. |
| `-d`, `--key-id <id>` | The identifier of the key. |
| `-i`, `--issuer <uuid>` | The issuer, for the key of a team. |
| `-f`, `--output-format <format>` | `normal` (default), `json` or `plist`. The log itself is always JSON. |
| `--no-progress` | Print only the result. |
| `-v`, `--verbose` | Print each request and how long it took. |

| Exit status | Meaning |
|---|---|
| 0 | The command worked. `info` also ends with 0 if the status is `Invalid`. |
| 1 | An error. `wait` also ends with 1 if Apple did not accept the submission, or after `--timeout`. |
| 64 | Wrong arguments. |

Apple does not document the exit status of its tool. In scripts for both tools, look at `status` in the output.

Results go to the standard output. Errors and notes go to the standard error output.

## Problems

| Message | What to do |
|---|---|
| `Apple refused the login` | Compare the identifier of the key and the issuer with App Store Connect. The key may be revoked, or an agreement with Apple may have to be accepted. |
| `The clock of this computer is ... behind that of the server` | Set the clock. A login is valid for minutes only. |
| `too many requests with this key` | Wait. Apple limits the requests of a key per hour. |
| `https is not possible` | The program was [built without a TLS library](../../common/docs/building.md#variables-of-the-tls-library). |

A request that only asks for something is repeated twice after a failure that may go away.

`https_proxy` and `no_proxy` select a proxy, `SSL_CERT_FILE` other root certificates (extensions).
