#pragma once
// A complete, shareable description of what's on screen: plane, formula parameters, centre and
// zoom. Serialised as plain "key=value" lines so it can be pasted into chats, notes, bug reports.
#include <optional>
#include <string>
#include <vector>

struct Location {
    std::string name;
    std::string re = "-0.5", im = "0";   // centre, as decimal strings (full precision)
    double depth = 0.0;                  // zoom = 10^depth
    bool julia = false;
    std::string juliaRe = "-0.8", juliaIm = "0.156";
    int power = 2;
    int maxIter = 0;                     // 0 = automatic

    std::string toString() const;
    static std::optional<Location> parse(const std::string& text);
};

// A few places worth visiting, including the ones used while developing the renderer.
const std::vector<Location>& builtinLocations();
