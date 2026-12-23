# Detached signatures

Use `-D` (`--detached`) to save the signature in a separate file.  
This works even if the input is read-only or already has an embedded signature.  
You can also sign individual files such as scripts, object files and static archives this way.

```sh
./codesign -s - --detached program.sig program
./codesign -dvvv -D program.sig program
./codesign -vv -D program.sig program
```

Signing leaves `program` unchanged and replaces `program.sig` if it exists.  
Pass the signature file explicitly when inspecting or verifying it.  
With `-D`, the tool ignores any embedded signature.  
Without `-D`, it does not look for a signature file next to the program.

For a bundle, sign nested components first and save the signature outside the bundle.  
The signature file includes the resource manifest.  
Even with `--deep`, detached signing leaves nested code untouched.  
Use `--deep` when verifying to check nested code recursively.

A detached Mach-O signature has one entry per CPU type.  
The tool rejects universal binaries
that contain two variants of the same CPU type, such as `arm64` and `arm64e`, because the format
cannot distinguish them.

For empty files, prefer the default identifier.  
On macOS 26, Apple's `codesign` rejected its
own detached signature for an empty file signed with `-i probe`.  
This tool verified the same signature successfully.
