# Launch and library constraints

A launch constraint restricts when macOS can start an executable.  
A library constraint restricts which libraries a process can load.  
Define each constraint in an XML or binary property list
using [Apple's constraint syntax](https://developer.apple.com/documentation/security/defining-launch-environment-and-library-constraints).

To check the signing identifier of a helper's parent process, save this dictionary as
`parent.plist`.  
Replace `org.example.App` with the expected identifier.  
The identifier alone does not establish who signed the parent app.

```xml
<dict>
    <key>signing-identifier</key>
    <string>org.example.App</string>
</dict>
```

```sh
./codesign -v --validate-constraint parent.plist
./codesign -s - --enforce-constraint-validity --launch-constraint-parent parent.plist helper
./codesign -dvvv helper
```

Use `--launch-constraint-self` for the executable itself, `--launch-constraint-responsible` for
the responsible process and `--library-constraint` for libraries.  
Each option takes a file path.

By default, signing reports validation warnings so you can use facts introduced by newer systems.  
Use `--enforce-constraint-validity` to fail the build on a validation error.  
Like Apple's tool on macOS 26, `--validate-constraint` can report a failed check and still exit
with status zero.  
The validator checks the structure and known facts. macOS evaluates the
rules when it launches a process or loads a library.

When signing again, use `--preserve-metadata=launch-constraints,library-constraints` to keep
both groups.  
Supplying any launch constraint replaces the entire launch group.  
Supplying a library constraint replaces only the library constraint.
