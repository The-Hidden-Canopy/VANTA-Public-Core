#include "vanta/project/asset_reference.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace vanta::project;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void test_relative_path_accepts_ordinary_paths() {
    require(validate_relative_path("textures/wall.tga").empty(), "an ordinary nested path must validate");
    require(validate_relative_path("wall.tga").empty(), "a top-level file must validate");
}

void test_relative_path_rejects_escape_and_absolute_forms() {
    require(!validate_relative_path("").empty(), "an empty path must be rejected");
    require(!validate_relative_path("/etc/passwd").empty(), "a leading slash must be rejected as absolute");
    require(!validate_relative_path("C:/example/wall.tga").empty(), "a drive-letter path must be rejected");
    require(!validate_relative_path("textures\\wall.tga").empty(), "backslashes must be rejected, not reinterpreted");
    require(!validate_relative_path("../../etc/passwd").empty(), "a '..' component must be rejected");
    require(!validate_relative_path("textures/../../../secrets.txt").empty(),
            "a '..' component anywhere in the path must be rejected");
    require(!validate_relative_path("textures/./wall.tga").empty(), "a '.' component must be rejected");
    require(!validate_relative_path("textures//wall.tga").empty(), "a doubled slash must be rejected");
    require(!validate_relative_path("textures/").empty(), "a trailing slash must be rejected");
}

void test_reference_list_rejects_duplicate_ids_and_paths() {
    const std::vector<AssetReference> unique{{1, AssetKind::texture, "a.tga"}, {2, AssetKind::mesh, "b.mesh"}};
    require(validate(unique).empty(), "a list of distinct ids and paths must validate");

    const std::vector<AssetReference> duplicate_id{{1, AssetKind::texture, "a.tga"}, {1, AssetKind::mesh, "b.mesh"}};
    require(!validate(duplicate_id).empty(), "two references sharing an id must be rejected");

    const std::vector<AssetReference> duplicate_path{{1, AssetKind::texture, "a.tga"},
                                                      {2, AssetKind::texture, "a.tga"}};
    require(!validate(duplicate_path).empty(), "two ids naming the same file must be rejected");

    const std::vector<AssetReference> bad_path{{1, AssetKind::texture, "../a.tga"}};
    require(!validate(bad_path).empty(), "an unsafe path anywhere in the list must fail the whole list");
}

} // namespace

int main() {
    try {
        test_relative_path_accepts_ordinary_paths();
        test_relative_path_rejects_escape_and_absolute_forms();
        test_reference_list_rejects_duplicate_ids_and_paths();
        std::cout << "VANTA asset reference tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "VANTA asset reference test failure: " << error.what() << '\n';
        return 1;
    }
}
