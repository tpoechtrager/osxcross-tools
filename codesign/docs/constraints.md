# Launch and library constraints

A launch constraint tells macOS who may start a program.  
A library constraint tells macOS which libraries it may load.

This example lets only one app start a helper. Save it as `parent.plist`:

```xml
<dict>
    <key>signing-identifier</key>
    <string>org.example.App</string>
</dict>
```

Check the file, then sign the helper with it:

```sh
./codesign -v --validate-constraint parent.plist
./codesign -s - --launch-constraint-parent parent.plist helper
./codesign -dvvv helper
```

The first command prints `Constraint validated successfully`.  
The output of the last one contains `Has Parent Launch Constraints`.

Anyone can use the same identifier for another app.  
Apple describes [all keys](https://developer.apple.com/documentation/security/defining-launch-environment-and-library-constraints), for example for the team ID.

## Options

| Option | Restricts |
|---|---|
| `--launch-constraint-self <file>` | the program itself, for example where it may be installed |
| `--launch-constraint-parent <file>` | the process that starts the program |
| `--launch-constraint-responsible <file>` | the app on whose behalf the program is started |
| `--library-constraint <file>` | the libraries that the program may load |

Unknown keys only cause a warning, because a newer macOS may know them.  
Add `--enforce-constraint-validity` to make them an error.

`--validate-constraint` returns status 0 even if the check fails, like Apple's tool on macOS 26.  
In a script, look for `Constraint validation failed` in the output.  
A file that cannot be read or is no property list with a dictionary ends with status 1.

## Signing again

A new signature does not keep the constraints. Pass them again or keep the old ones:

```sh
./codesign -f -s - --preserve-metadata=launch-constraints,library-constraints helper
```

If you pass one launch constraint, all old launch constraints are replaced.  
A library constraint only replaces the old library constraint.
