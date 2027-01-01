# Code of conduct

DarkOS is a learning project, and beginners are welcome.

Be decent to people. Criticize the code, not whoever wrote it. Insults and harassment get removed, and anyone who keeps it up gets blocked.

## Bugs and questions

[Open an issue](https://github.com/Sai-sys-cmd/Dark-Operating-System/issues). For a bug, say what you typed, what you expected and what happened instead. If you got the crash screen, add a screenshot of it.

## Changing the code

1. Fork the repo on GitHub, then download your fork and start a branch:

   ```sh
   git clone https://github.com/YOUR_USERNAME/Dark-Operating-System.git
   cd Dark-Operating-System
   git checkout -b my-change
   ```

2. Make your change and try it with `make run`. The README says [what to install first](README.md#run-it-on-your-computer) and [where everything is](README.md#how-it-works).

3. Run the tests:

   ```sh
   make test
   ```

4. Commit it and push it to your fork:

   ```sh
   git add .
   git commit -m "What you changed"
   git push origin my-change
   ```

5. Open a pull request that says what you changed and why. GitHub runs the tests again there.

A few things to know:

- **Style:** match the code around yours. Compiler warnings count as errors.
- **New features** need a test in [`tests/run.py`](tests/run.py).
- **New commands** go in [`commands.c`](src/impl/kernel/commands.c) and [COMMANDS.md](COMMANDS.md).
- **New programs** are the easiest place to start. The README has [a short example](README.md#write-your-own-program).
- **Big changes:** open an issue first, so you don't spend a week on something that doesn't fit.
