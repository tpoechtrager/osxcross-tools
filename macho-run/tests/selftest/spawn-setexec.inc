// What macOS 27.3 says for each case of spawn-setexec.c (./spawn-setexec -record).
"error 9, unchanged", // 1
"cwd=top group=old session=old std=111 20=kept 21=a 24=a", // 2
"cwd=top group=old session=old std=111 20=b 24=b", // 3
"cwd=top group=old session=old std=111 20=b 24=kept", // 4
"cwd=top group=old session=old std=111 20=a 21=kept", // 5
"cwd=top group=old session=old std=111 20=b", // 6
"cwd=top group=old session=old std=111 20=a", // 7
"error 9, unchanged", // 8
"cwd=sub group=old session=old std=111 20=kept 23=sub/x 24=x", // 9
"cwd=sub group=old session=old std=111 20=kept 23=sub/x 24=x", // 10
"cwd=top group=old session=old std=000 20=kept 23=kept", // 11
"cwd=top group=old session=old std=111 20=a 21=a 24=a", // 12
"cwd=top group=old session=old std=111 20=kept 23=a", // 13
"cwd=sub group=old session=old std=111 20=kept", // 14
"cwd=sub group=old session=old std=111 20=kept 25=sub", // 15
"cwd=top group=old session=old std=111 20=kept 24=kept 26=fifo 27=fifo2", // 16
"cwd=top group=old session=old std=111 20=kept 24=kept locked", // 17
"cwd=top group=own session=old std=111 20=kept", // 18
"cwd=top group=own session=own std=111 20=kept", // 19
"error 2, unchanged, file made", // 20
"error 13, unchanged", // 21
"error 9, unchanged", // 22
"error 2, unchanged", // 23
"error 9, unchanged", // 24
"error 2, unchanged", // 25
"error 20, unchanged", // 26
"error 20, unchanged", // 27
"killed by signal 9", // 28
"killed by signal 9", // 29
"error 9, unchanged", // 30
"error 9, unchanged", // 31
"killed by signal 9", // 32
"error 2, unchanged locked", // 33
"cwd=top group=old session=old std=111 24=kept locked", // 34
"error 9, unchanged", // 35
"error 20, unchanged", // 36
"error 9, unchanged", // 37
"error 9, unchanged", // 38
"cwd=? group=old session=old std=111 26=fifo 27=fifo2", // 39
