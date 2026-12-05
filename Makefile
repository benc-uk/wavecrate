POWERSHELL = powershell.exe

debug: FORCE
	$(POWERSHELL) -NoProfile -File ".\scripts\build.ps1" -Configuration Debug

release: FORCE
	$(POWERSHELL) -NoProfile -File ".\scripts\build.ps1" -Configuration Release

clean: clean-debug clean-release

clean-debug: FORCE
	$(POWERSHELL) -NoProfile -File ".\scripts\build.ps1" -Configuration Debug -Clean

clean-release: FORCE
	$(POWERSHELL) -NoProfile -File ".\scripts\build.ps1" -Configuration Release -Clean

# FORCE keeps the targets usable with both GNU Make and Microsoft NMake.
FORCE:
