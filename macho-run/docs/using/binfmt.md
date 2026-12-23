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

Register with `-F` if the path of `macho-binfmt` does not exist inside the chroot or container.  
The kernel then opens the file at registration, so register again after you rebuild the loader.

An Android phone with a Linux chroot uses the binfmt_misc of the Android kernel.  
Run `grep binfmt /proc/filesystems` as root inside the chroot to see whether the kernel has it.  
Registration on a phone is not tested.
