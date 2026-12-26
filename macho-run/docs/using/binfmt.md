# Run Mach-O files directly

On Linux, binfmt_misc can start Mach-O files without `macho-run` in front.  
You can run `./clang --version` directly, and programs found through `PATH` work too.

- [Register](#register)
- [Options for programs](#options-for-programs)
- [Chroots and containers](#chroots-and-containers)

## Register

Check that binfmt_misc is available.

```sh
tools/binfmt.sh status
```

If it is not mounted, mount it as root.  
The kernel needs `CONFIG_BINFMT_MISC`, which an Android kernel may lack.

```sh
sudo mount -t binfmt_misc binfmt_misc /proc/sys/fs/binfmt_misc
```

Register `macho-run`. With `-n`, the script only prints what it would do.

```sh
tools/binfmt.sh -n register
sudo tools/binfmt.sh register
```

Use `unregister` to remove the entries again.  
They contain the absolute path of `macho-binfmt`, so register again after you move the directory.

Registrations are lost at reboot.  
Let systemd-binfmt load them to make them permanent.

```sh
tools/binfmt.sh conf | sudo tee /etc/binfmt.d/macho-run.conf
sudo systemctl restart systemd-binfmt
```

## Options for programs

Programs started this way choose between native execution and Unicorn as they do with `macho-run`.  
Set `MACHO_RUN_UNICORN=1` to force Unicorn.  
Use the `macho-run` command to pass options such as `--arch` or `--env`.

## Chroots and containers

The entries also apply inside chroots and containers.  
The `macho-run` directory must exist there under the same path, because `macho-run` loads its runtime from it.  
For a chroot, you can mount it, for example:

```sh
sudo mkdir -p /path/to/chroot/opt/macho-run
sudo mount --bind /opt/macho-run /path/to/chroot/opt/macho-run
```

The loader also needs its shared libraries there, such as `libstdc++`.  
A static loader does not need them. Build it with `make STATIC=1`.

## Android

A Linux chroot on an Android phone uses the kernel of Android, which may not support binfmt_misc.  
This command prints a line if it does:

```sh
grep binfmt_misc /proc/filesystems
```
