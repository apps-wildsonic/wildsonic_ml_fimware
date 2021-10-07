# Wildly Listen Firmware 2.0

Firmware is designed to support different platforms (e.g. Simulation, Teensy, and MAX78000)

## 1. Environment Setup

### 1.1 Local Repository setup
**IMPORTANT**: Make sure to add GitHub SSH Keys to your local system before cloning the repository.\
Guide: [Add SSH key to GitHub](https://docs.github.com/en/github/authenticating-to-github/generating-a-new-ssh-key-and-adding-it-to-the-ssh-agent)

```
git clone --recurse-submodules git@github.com:wildlytech/wildly_listen_firmware_2.git
```
OR
```
git clone git@github.com:wildlytech/wildly_listen_firmware_2.git
git submodule update --init --recursive
```

**For specific branch**:
```
git clone --recurse-submodules -b <branch_name> git@github.com:wildlytech/wildly_listen_firmware_2.git
```

**Cloning your fork**: Same procedure as above but make sure git path matches your fork, which is of format:
```
git@github.com:<YOUR GITHUB ID>/wildly_listen_firmware_2.git
```

On Windows, make sure to clone the repo to a directory somewhere below C: drive, not under WSL home directory.
You will use Ubuntu 20.04 WSL2 terminal to build. Then in WSL2 terminal you can navigate to that folder via /mnt/c/.
Setup for WSL2 tools is the same as Linux.

### 1.2 Upstream remote repository
When cloning a forked repository, it is recommended that an **upstream** remote repository is added pointing to the original repository. This allows the developer to merge changes from the main repository into their local code. This is especially needed for resolving conflicts.

#### 1.2.1 Setup upstream remote repository

To add **upstream** remote repository:
```
git remote add upstream git@github.com:wildlytech/wildly_listen_firmware_2.git
```

You should now have **origin** and **upstream** remote repositories for your cloned code.

#### 1.2.2 View remote repositories

To view remote repositories that were set up:
```
git remote -v
```

#### 1.2.3 Merge changes that were pushed into upstream repository

To pull changes from main branch on **upstream** remote repository:
```
git pull upstream main
```

#### 1.2.4 Pull changes that were pushed into origin repository

To pull changes from branch on **origin** remote repository:
```
git pull origin <branch name>
```

#### 1.2.5 Push changes to origin repository

To push changes to branch on **origin** remote repository:
```
git push origin HEAD
```

### 1.3 Compiler setup

#### 1.3.1 Simulation
We use the GNU tools for compile. This comes standard in Linux environment. SIM requires no additional tools.

#### 1.3.2 MAX78000

On Linux, a shortcut to installing ARM GNU tools:
```
sudo apt-get install gcc-arm-none-eabi
```

On Linux, to install RISCV GNU tools:
```
sudo apt install npm
sudo npm install --global xpm@latest
xpm install --global @xpack-dev-tools/riscv-none-embed-gcc@10.1.0-1.1.1 --verbose
```

Add the following to ~/.bashrc
```
# Add riscv gcc path
export PATH="/home/$USER/.local/xPacks/@xpack-dev-tools/riscv-none-embed-gcc/10.1.0-1.1.1/.content/bin:$PATH"
```

Other tools:
```
sudo apt install srecord
```

For more information, check out the [Install Developer Tools Guide](https://github.com/MaximIntegratedAI/MaximAI_Documentation/blob/master/MAX78000_Evaluation_Kit/README.md#installing-the-developer-tools-linux).

Also check out the [Install RISCV Tools Guide](https://xpack.github.io/riscv-none-embed-gcc/install/)

<br>

## 2. Build

### 2.1 Clean all files from all builds

To clean:
```
cd build
make clean
```

### 2.2 Compile

To build SIM target (output file should be build/out/SIM/SIM.out):
```
cd build
make TARGET=SIM
```

To build for Maxim target (output file should be build/out/MAX78000/MAX78000-combined.elf):
```
cd build
make -j TARGET=MAX78000
```

On WSL2, since you checked out the project folder somewhere in C: drive. You can navigate to that folder via the mounted /mnt/c/ drive in the WSL2 terminal.

### 2.3 Lint

Code format is enforced by clang-format. To check if code is correct:
1. Install docker
2. Build and run docker with clang formats
```
sudo docker build -t clang-format-lint github.com/DoozyX/clang-format-lint-action
sudo docker run -it --rm --workdir /src -v $(pwd):/src clang-format-lint --clang-format-executable /clang-format/clang-format12 -r --exclude .git .
```

Alternatively you can install the VS code plugin to format your code.
Make sure to install clang-format:
```
sudo apt install clang-format-12
```

Then add the following lines to your .vscode/settings.json:
```
"clang-format.executable": "/usr/bin/clang-format-12",
"editor.formatOnSave": true
```

### 2.4 Spellcheck

Spelling in in-code comments and variable names are checked in the workflow.

To install:
```
sudo apt-get install aspell=0.60.8-1ubuntu0.1
pip3 install pyspelling==2.7.2
```

To run:
```
pyspelling -v
```

If a word is falsely identified as an error, then an exception to spellcheck needs to be added.
The word can be added to build/pyspelling-en-custom.txt


## 3. Editor/IDE Setup

### 3.1 VS Code

Project files are already created. Just open the project by navigating to the project directory and typing:
```
code .
```

#### 3.1.1 VS Code plugins that need to be installed
1. C/C++ - Microsoft
2. Clang-Format - xaver
3. Code Spell Checker - Street Side Software
4. Docker - Microsoft
5. docs-markdown - Microsoft
6. Doxygen Document Generator - Christoph Schlosser
7. PlantUML - jebbs

#### 3.1.2 Running SIM

You need to build the binary first. But then hit the play button in VS code to start the SIM debug with gdb.

### 3.2 Eclipse

To be used on Windows via Maxim SDK Software.

Since the project and launch files are already created, just include the project in your workspace via **File->Open Projects from File System...**

Build is not supported on Windows and Eclipse is only used for launching the debug. Use the WSL2 terminal to compile.

#### 3.2.2 Running on Max78000 Fthr Board

Just hit the debug button for target **WLF**
