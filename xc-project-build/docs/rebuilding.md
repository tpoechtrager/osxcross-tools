# Rebuilding and cleaning

- [Building again](#building-again)
- [Scripts](#scripts)
- [Cleaning](#cleaning)
- [Builds at the same time](#builds-at-the-same-time)
- [If a build fails](#if-a-build-fails)

## Building again

Run the same command again after a change. Only the affected files are built.  
This also works for changed headers, libraries and build settings, and after an update of the compiler.

If you remove a resource or header from a target, it is removed from the app or framework as well.

## Scripts

A script of the project (a *Run Script* phase) runs in every build, unless it declares its outputs in Xcode.  
With declared outputs, it runs only if one of its inputs changed or an output is missing.  
Files in the input and output file lists (`.xcfilelist`) count too.

Scripts run with the programs of your system, which can differ from those of macOS.  
Two forms of macOS work anyway (extension):

| Form in the script | Runs as | Hosts that need it |
|---|---|---|
| `sed -i '' ...` | `sed -i ...` | Linux with GNU or busybox `sed`, OpenBSD |
| `ln -h ...`, also combined as in `ln -sfh` | `ln -n ...` | Linux |

This applies to *Run Script* phases, build rules with a script, external build tool targets  
and the pre-actions and post-actions of schemes.  
A `sed` and an `ln` in a directory below `~/.cache/xc-project-build/script-tools/` (or below  
`XDG_CACHE_HOME`) do this, one directory for each set of programs that a host needs.  
The directory is in front of the `PATH` of the script. They change only these options and then run  
the next `sed` or `ln` in `PATH`. If the directory cannot be written, scripts keep their `PATH`.

The options are not translated if the script:

- calls the program by its path, such as `/bin/ln -sfh`,
- puts other directories in front of `PATH`, such as `PATH=/usr/bin:$PATH`, or clears it with `env -i`.

Linux and BSD have no `plutil`, `PlistBuddy` or `ditto` of macOS. Scripts find  
[plutil](../../plutil/README.md), [PlistBuddy](../../PlistBuddy/README.md) and  
[ditto](../../ditto/README.md) of these tools by their names in the same way, if they are next to  
`xc-project-build` or in `PATH`. Next to it wins, so that another program named `plutil`, such as the one of  
a Swift toolchain, is not used.

Projects often name these three by their paths of macOS. If your system has no file there,  
`/usr/bin/plutil`, `/usr/libexec/PlistBuddy` and `/usr/bin/ditto` in the text of a script are replaced  
by the paths of the links. This applies to scripts of sh, bash, dash, ksh and zsh, and the log  
says so. Only whole paths are replaced, not  
`$DEVELOPER_DIR/usr/bin/plutil` or `"$DEVELOPER_DIR"/usr/bin/plutil`. There is no parser for the script,  
so a path in a comment, a here document or an `echo` is replaced too.

Files of the project are never changed. A `.sh` file that a script calls keeps its paths. For it, make links  
at these paths, for example

```sh
sudo ln -s "$(command -v plutil)" /usr/bin/plutil
sudo ln -s "$(command -v PlistBuddy)" /usr/libexec/PlistBuddy
sudo ln -s "$(command -v ditto)" /usr/bin/ditto
```

Other differences remain, for example `mktemp -t`. Also `sed -i .bak` with a space keeps the meaning  
of your `sed`. Change the script, or put a program with the behavior of macOS into `PATH`.

## Cleaning

```sh
./xc-project-build -project MyApp.xcodeproj -alltargets clean
./xc-project-build -project MyApp.xcodeproj -alltargets clean build
```

The second command builds everything from scratch.

- **With `-target` or `-alltargets`,** `clean` deletes the whole directory `build/`,  
  or the directories in the settings `SYMROOT`, `OBJROOT` and `CONFIGURATION_BUILD_DIR`.  
  Relative paths in these settings start at the directory of the project.
- **With `-scheme`,** it deletes the products and intermediate files of the targets in the scheme.

**Everything in these directories is deleted**, including files that you put there yourself.

`clean` only deletes directories that a build has created.  
If a directory existed before the first build, even an empty one, `clean` deletes nothing and ends with status 65.  
The same happens if it contains a file or folder of the project.  
In these cases, delete the old products yourself. This also applies to DerivedData, unlike in Xcode.

To recognize its directories, a build puts a file `.xc-project-build-directory` into each of them.  
Files that a script writes outside of the build directories stay.

## Builds at the same time

Only one build or `clean` can use a build directory at a time. A second one ends with status 65.  
This also happens if a script of the project builds the same project again.

To run several builds at the same time, set another `OBJROOT` and `SYMROOT` for each of them.  
On network file systems such as NFS, `xc-project-build` may not notice that another build is running.

## If a build fails

The other files are still compiled, but nothing is linked.  
At the end, `xc-project-build` lists the commands that failed. The status is 65.
