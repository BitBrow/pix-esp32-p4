# Pix ESP32-P4 development

Build the ESP32-P4 projects on a Linux host using the ESP-IDF revision in [build and flash](docs/build-and-flash.md). Use the target machine's USB connection for firmware and Windows display tests. Keep local host, share and UART settings in `.local/` or the private development workspace.

Chip-specific firmware stays in this repository. Update upstream protocol fixtures in `pix-studio` when a wire-format or discovery change is intentional. Run [the build script](tools/build.sh) after moving or modifying firmware. Use source builds during development and prepare share packages when the owner requests release.
