#include "Location.hpp"

#include <charconv>
#include <sstream>

std::string Location::toString() const
{
    std::ostringstream o;
    o << "re=" << re << "\nim=" << im << "\ndepth=" << depth << "\nplane=" << (julia ? "julia" : "mandelbrot")
      << "\npower=" << power;
    if (julia) o << "\njulia_re=" << juliaRe << "\njulia_im=" << juliaIm;
    if (maxIter > 0) o << "\nmax_iter=" << maxIter;
    o << "\n";
    return o.str();
}

std::optional<Location> Location::parse(const std::string& text)
{
    Location loc;
    bool any = false;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        while (!val.empty() && (val.back() == '\r' || val.back() == ' ')) val.pop_back();
        try {
            if (key == "re") loc.re = val;
            else if (key == "im") loc.im = val;
            else if (key == "depth") loc.depth = std::stod(val);
            else if (key == "plane") loc.julia = val == "julia";
            else if (key == "power") loc.power = std::stoi(val);
            else if (key == "julia_re") loc.juliaRe = val;
            else if (key == "julia_im") loc.juliaIm = val;
            else if (key == "max_iter") loc.maxIter = std::stoi(val);
            else continue;
        } catch (...) {
            return std::nullopt;
        }
        any = true;
    }
    if (!any) return std::nullopt;
    return loc;
}

const std::vector<Location>& builtinLocations()
{
    static const std::vector<Location> locs = [] {
        std::vector<Location> v;
        auto add = [&](std::string name, std::string re, std::string im, double depth) -> Location& {
            Location l;
            l.name = std::move(name);
            l.re = std::move(re);
            l.im = std::move(im);
            l.depth = depth;
            v.push_back(l);
            return v.back();
        };
        add("Whole Mandelbrot set", "-0.5", "0", 0);
        add("Seahorse valley (1e14)", "-0.743643887037158704752191506114774", "0.131825904205311970493132056385139", 14);
        add("Spiral galaxy (1e20)", "-0.743643887037158704752191506114774", "0.131825904205311970493132056385139", 20);
        add("Rings around a minibrot (1e31)", "-0.743643887037158704752191506114774",
            "0.131825904205311970493132056385139", 31);
        add("Misiurewicz point c = i (1e300)", "0", "1", 300);
        add("Misiurewicz point c = i (1e1000)", "0", "1", 1000);
        Location& rabbit = add("Julia: Douady rabbit", "0", "0", 0);
        rabbit.julia = true;
        rabbit.juliaRe = "-0.122561166876654";
        rabbit.juliaIm = "0.744861766619744";
        Location& dendrite = add("Julia: dendrite c = i", "0", "0", 0);
        dendrite.julia = true;
        dendrite.juliaRe = "0";
        dendrite.juliaIm = "1";
        Location& spiral = add("Julia: c = -0.8 + 0.156i", "0", "0", 0);
        spiral.julia = true;
        Location& cubic = add("Cubic set z^3 + c (1e12)", "0.36035172636674484", "0.7080045343852858", 12);
        cubic.power = 3;
        return v;
    }();
    return locs;
}
