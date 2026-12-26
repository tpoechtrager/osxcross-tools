# Detached signatures

A detached signature is stored in its own file, and the signed file stays unchanged.  
Use it for files that you cannot change, and for [scripts](file-types.md#scripts-and-static-libraries).

```sh
./codesign -s - --detached program.sig program
./codesign -vv -D program.sig program
./codesign -dvvv -D program.sig program
```

`-D` is the short form of `--detached`.  
An existing `program.sig` is replaced, and a signature inside of `program` is ignored.  
Without `-D`, `codesign` does not look for `program.sig`.

## Apps

Sign the frameworks and plug-ins of the app first. `--deep` does not sign them in this case.  
The signature file must be outside of the app:

```sh
./codesign -s - --detached Example.sig Example.app
./codesign -vv --deep -D Example.sig Example.app
```

## Limits

- **Universal binaries** with two variants of the same CPU, such as `arm64` and `arm64e`, cannot be signed this way.  
  A detached signature stores one signature for each CPU type.  
  Apple's `codesign` writes such a file, but then rejects it for one of the two variants.
- **Empty files:** do not use `-i`. Apple's `codesign` on macOS 26 rejects such a signature.
