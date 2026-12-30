# Apple's notary service

> [!WARNING]
> These commands follow [Apple's documentation](https://developer.apple.com/documentation/notaryapi) and were  
> tested with a server of our own. **They were never tried with Apple's service.**

- [The key](#the-key)
- [Submitting](#submitting)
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

They take the same values as the options. The first one takes the path of the file, not the key itself.

The program never prints the key or what it signs with it, also not with `--verbose`.

Each request names `notarytool` and the commit of its build in `User-Agent`, and nothing about your computer.

An Apple ID with a password and the profiles of a keychain do not work here. The program says so.

## Submitting

First check the software, then submit an archive of it:

`$ISSUER` in the commands is the issuer ID that App Store Connect shows with the keys of a team.

```sh
notarytool check Example.app
notarytool submit Example.zip --wait --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer "$ISSUER"
```

`submit` takes ZIP archives, disk images and signed installer packages up to 5 GiB. It looks only at the format of the  
file and not into it. `--no-check` (extension) and `--force` turn this off.

```text
Conducting pre-submission checks for Example.zip and initiating connection to the Apple notary service...
Submission ID received
  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041
Successfully uploaded file
  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041
  path: /home/user/Example.zip
Waiting for processing to complete.
Current status: In Progress
Current status: Accepted
Processing complete
  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041
  status: Accepted
```

Keep the `id`. With it, you can look at the submission later.

| Option | What it does |
|---|---|
| `--wait` | Wait until Apple has processed the submission, as [`wait`](#waiting) does. |
| `--no-wait` | Do not wait (default). |
| `--timeout <number>[s\|m\|h]` | With `--wait`: stop waiting after this time. |
| `--webhook <url>` | Apple calls this address when the submission is processed. |
| `--s3-acceleration` | Upload to the accelerated address (default). |
| `--no-s3-acceleration` | Upload to `s3.us-west-2.amazonaws.com` instead of the accelerated address, for example because of a firewall. |

The file goes to Apple's storage at Amazon. If the upload fails, it is tried again twice. After that:

- Exit status 1: the submission stays without software. Submit the file again.
- Exit status 2: Amazon got the whole file, but its answer is missing or says nothing about the result. Apple may be  
  processing the submission. Look at it with `info` before you submit the file again.

The request for a new submission is never repeated, because Apple may have got the first one: look at `history` before  
you try again.

After a successful submission, Gatekeeper finds the ticket online. To let it also work offline, attach the ticket  
with [`stapler`](../../stapler/README.md). It cannot fetch tickets from Apple, so you have to get the ticket  
elsewhere, for example from a copy of the same build that was stapled on a Mac:

```sh
notarytool wait "$ID" --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer "$ISSUER" &&
  stapler staple --ticket Stapled.app/Contents/CodeResources Example.app
```

A ZIP archive cannot be stapled. Staple the app that is in it, or submit a disk image or a package.

## Looking at submissions

`$ID` is the `id` that `submit` printed.

```sh
notarytool history --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer "$ISSUER"
notarytool info "$ID" --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer "$ISSUER"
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
notarytool wait "$ID" --timeout 30m --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer "$ISSUER"
```

`wait` asks for the status every 5 to 30 seconds until Apple has processed the submission. It goes on after failures  
of the network or of Apple's service, but ends after ten in a row.

`--timeout <number>[s|m|h]` stops the waiting. The number has 1 to 6 digits and is in seconds  
without a unit. Apple goes on with the submission, so you can call `wait` again. No  
request starts after this time or goes on longer. The one exception is the system's search for the address of the  
server, which has its own limits.

## The log

```sh
notarytool log "$ID" log.json --key AuthKey_2X9R4HXF34.p8 --key-id 2X9R4HXF34 --issuer "$ISSUER"
```

Apple's log is JSON. Its list `issues` has the reasons if the submission was not accepted, and may have warnings if it was.  
`log` writes it to the file named after the ID. Without a file name, it prints it. `check` finds many of these [problems](check.md#rules) before you submit.

## Options

| Option | What it does |
|---|---|
| `-k`, `--key <file>` | The private key. |
| `-d`, `--key-id <id>` | The identifier of the key. |
| `-i`, `--issuer <uuid>` | The issuer, for the key of a team. |
| `-f`, `--output-format <format>` | `normal` (default), `json` or `plist`. The log itself is always JSON. |
| `--progress` | Also print the steps of `submit` and `wait` (default). Only with the output format `normal`. |
| `--no-progress` | Print only the result. |
| `-v`, `--verbose` | Print each request and how long it took. |

| Exit status | Meaning |
|---|---|
| 0 | The command worked. `info` also ends with 0 if the status is `Invalid`. |
| 1 | An error, also if the output cannot be written. `wait` and `submit --wait` also end with 1 if Apple did not accept the submission, or after `--timeout`. |
| 2 | `submit` does not know whether the upload worked, see [Submitting](#submitting). |
| 64 | Wrong arguments. |

Apple does not document the exit status of its tool. In scripts for both tools, look at `status` in the output.

Results go to the standard output. Errors and notes go to the standard error output.

## Problems

| Message | What to do |
|---|---|
| `Apple refused the login` | Compare the identifier of the key and the issuer with App Store Connect. The key may be revoked, or an agreement with Apple may have to be accepted. |
| `The clock of this computer is ... behind that of the server` | Set the clock. A login is valid for minutes only. |
| `too many requests with this key` | Wait. Apple limits the requests of a key per hour. |
| `Apple's service names the storage ...` | Apple may have changed its service, and this program is too old. |
| `https is not possible` | The program was [built without a TLS library](../../common/docs/building.md#variables-of-the-tls-library). |

A request that only asks for something is repeated twice after a failure that may go away.

`https_proxy` and `no_proxy` select a proxy, `SSL_CERT_FILE` other root certificates (extensions).
