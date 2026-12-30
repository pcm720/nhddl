# Contributing to NHDDL

## Adding a UI language

UI strings are compiled into the ELF.  
Each language is represented by one C header file.

1. Fork the repository.
2. Copy [`include/ui/lang/en.h`](include/ui/lang/en.h) to `include/ui/lang/<code>.h` (e.g. `ja.h`).
3. Rename the macros and tables (`UI_LANG_*_CODE`, `UI_LANG_*_NAME`, `ui_str_*`, and `neutrino_str_*`) and translate the string literals. Keep array order identical to the `UIStrID` and `NeutrinoStrID` enums in [`include/ui/strings.h`](include/ui/strings.h).
4. Include `ui/lang/<code>.h` in [`src/ui/strings.c`](src/ui/strings.c) and append an entry to `s_langs`.
5. Open a pull request with the changes.

When adding new strings, register the string IDs in `include/ui/strings.h` and add a value to each language header.
