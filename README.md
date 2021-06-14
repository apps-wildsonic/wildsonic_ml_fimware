# Wildly Listen Firmware 2.0

Firmware is designed to support different platforms (e.g. simulation, Teensy, and MAX78000)

Build must be done on Unix-based environment

To clean:
```
cd build
make clean
```

To build SIM target (output file should be build/out/SIM/SIM.out):
```
cd build
make SIM
```

Code format is enforced by clang-format. To check if code is correct:
1. Install docker
2. Build and run docker with clang formats
```
docker build -t clang-format-lint github.com/DoozyX/clang-format-lint-action
sudo docker run -it --rm --workdir /src -v $(pwd):/src clang-format-lint --clang-format-executable /clang-format/clang-format12 -r --exclude .git .
```