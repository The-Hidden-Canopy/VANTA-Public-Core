// Portions derived from The Hidden Canopy LLC, VANTA_Engine.
// Source: https://github.com/The-Hidden-Canopy/VANTA_Engine
// Public-core copy licensed under Apache-2.0; see LICENSE. Original attribution retained.
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
