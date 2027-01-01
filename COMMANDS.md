# Every DarkOS command

Fill in the parts in `<...>` yourself. In DarkOS, `help` lists the names and `help <command>` explains one.

## Files

| Type this | What it does |
| --- | --- |
| `ls` | List files |
| `ls <directory>` | List files in another directory |
| `ls -l` | List files with their size and time |
| `cd <directory>` | Go to a directory |
| `cd ..` | Go up one directory |
| `cd` | Go to `/home` |
| `pwd` | Show where you are |
| `cat <file>` | Show a file |
| `echo <text>` | Print text |
| `echo <text> > <file>` | Write text to a file |
| `echo <text> >> <file>` | Add text to the end of a file |
| `touch <file>` | Make an empty file |
| `mkdir <directory>` | Make a directory |
| `rmdir <directory>` | Remove an empty directory |
| `rm <file>` | Delete a file |
| `rm -r <directory>` | Delete a directory and everything in it |
| `cp <from> <to>` | Copy a file |
| `cp -r <from> <to>` | Copy a directory |
| `mv <from> <to>` | Move or rename |
| `find` | List everything below where you are |
| `find <directory>` | List everything below a directory |
| `find <directory> <name>` | Find files by part of their name |
| `grep <text> <file>` | Show the lines that contain some text |
| `wc <file>` | Count lines, words and bytes |

## Programs and games

| Type this | What it does |
| --- | --- |
| `edit <file>` | Edit a file, or write a new one |
| `snake` | Play Snake |
| `pong` | Play Pong, alone or with a friend |
| `intruder` | Attack the kernel by reading its memory, and get stopped |
| `intruder read` | The same |
| `intruder write` | Try to overwrite the kernel |
| `intruder ask` | Try to trick the kernel into leaking its memory |
| `intruder freeze` | Try to stop everything else from running |
| `intruder inject` | Try to run data as code |
| `intruder overflow` | Use up all of its stack |

## Tasks

| Type this | What it does |
| --- | --- |
| `ps` | List running tasks |
| `top` | Watch what is using the CPU |
| `kill <id>` | Stop a task (`ps` shows the ids) |
| `sleep <seconds>` | Wait |
| `spin` | Keep the CPU busy until you press Ctrl+C |
| `spin &` | The same, in the background |

## System

| Type this | What it does |
| --- | --- |
| `sysinfo` | Show the CPU, memory, disk and uptime |
| `free` | Show memory use |
| `date` | Show the date and time |
| `uptime` | Show how long DarkOS has been running |
| `hostname` | Show this machine's name |
| `hostname <name>` | Rename this machine |
| `whoami` | Show who you are |
| `reboot` | Save your files and restart |
| `shutdown` | Save your files and turn off |
| `exit` | Same as `shutdown` |

## Disk

| Type this | What it does |
| --- | --- |
| `sync` | Save your files to the disk |
| `df` | Show how much space files use |
| `du` | Show the size of everything here |
| `du <directory>` | Show the size of everything in a directory |
| `mkfs --erase-disk` | Erase the disk and set it up for DarkOS |

## Other

| Type this | What it does |
| --- | --- |
| `help` | List the commands |
| `help <command>` | Show how to use one |
| `clear` | Clear the screen |
| `history` | Show what you typed before |
| `selftest` | Check that the kernel works |
| `crash null` | Crash DarkOS by using a null pointer |
| `crash divide` | Crash it by dividing by zero |
| `crash stack` | Crash it by running out of stack |
| `crash heap` | Crash it by freeing memory twice |

## Combining commands

| Type this | What it does |
| --- | --- |
| `<a> \| <b>` | Give the output of one command to another, like `ls \| wc` |
| `<a> > <file>` | Put the output in a file |
| `<a> >> <file>` | Add the output to the end of a file |
| `<a> &` | Run it in the background |

## Keys

| Press | What it does |
| --- | --- |
| Tab | Complete a name |
| Up, Down | Go through what you typed before |
| Page Up, Page Down | Scroll |
| Ctrl+C | Stop a command |
| Ctrl+S | Save, in `edit` |
| Ctrl+X | Leave `edit` |
| W A S D or the arrows | Steer, in `snake` |
| W and S | Move player 1, in `pong` |
| I and K | Move player 2, in `pong` |
| P | Pause, in `snake` and `pong` |
| Q | Quit, in `top`, `snake` and `pong` |
