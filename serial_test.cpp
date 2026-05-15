#include "serial_reader.h"
#include <cstdio>
#include <string>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::printf("Usage: %s <COM_port>\n", argv[0]);
        std::printf("Example: %s COM18\n", argv[0]);
        return 1;
    }

    SerialReader serial;
    if (!serial.open(argv[1], 115200)) {
        std::fprintf(stderr, "Failed to open %s\n", argv[1]);
        return 1;
    }
    std::printf("Opened %s at 115200 baud. Reading lines (Ctrl+C to stop)...\n", argv[1]);

    std::string line;
    while (true) {
        if (!serial.readLine(line)) continue;  // no data yet, keep trying

        // Parse the two comma-separated integers
        std::size_t comma = line.find(',');
        if (comma == std::string::npos) {
            std::printf("Malformed line: \"%s\"\n", line.c_str());
            continue;
        }

        int pot0 = std::atoi(line.substr(0, comma).c_str());
        int pot1 = std::atoi(line.substr(comma + 1).c_str());

        std::printf("Pot 0: %4d   Pot 1: %4d\n", pot0, pot1);
    }

    return 0;
}