PYINSTALLER=pyinstaller

DEFAULT_GOAL := config_app.exe

all: dist/config_app.exe

dist/config_app.exe: config_app.py
	$(PYINSTALLER) --onefile --windowed config_app.py