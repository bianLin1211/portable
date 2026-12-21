#include "vibra/measurement_xml.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

int failures = 0;

void check(bool condition, const char* label) {
    if (!condition) {
        std::printf("FAIL %s\n", label);
        ++failures;
    }
}

std::size_t occurrences(const std::string& text, const std::string& needle) {
    std::size_t count = 0;
    std::size_t begin = 0;
    while ((begin = text.find(needle, begin)) != std::string::npos) {
        ++count;
        begin += needle.size();
    }
    return count;
}

int self_test() {
    using vibra::portable::MeasurementFactorInput;
    using vibra::portable::PrimaryMeasurementXmlInput;
    using vibra::portable::format_primary_measurement_xml;
    std::array<MeasurementFactorInput, 50> rows{};
    for (auto& row : rows) {
        row.title = "";
        row.id = "VI_VAR_TEST_0";
    }
    rows[0].title = "A&B<C>";
    rows[0].mean = 23.8561782836914062f;
    rows[0].sigma = 1.5f;
    rows[0].vi = -0.0f;
    rows[0].b_min = -1.0f;
    rows[0].c_min = 0.5f;
    rows[0].b_max = 0.0f;
    rows[0].c_max = 100.0f;
    rows[1].title = "second";
    rows[1].id = "VI_VAR_TEST_1_&<>";
    rows[49].id = "VI_VAR_TEST_LAST";
    PrimaryMeasurementXmlInput input{rows.data(), rows.data(), rows.data(), rows.size()};
    std::string output = "unchanged";
    check(format_primary_measurement_xml(input, output), "format observed-50-id");
    const std::string prefix =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<stat>\n"
        "\t<M>\n\t\t<item>\n\t\t\t<title>A&amp;B&lt;C&gt;</title>\n"
        "\t\t\t<M>23.8561782836914062</M>\n"
        "\t\t\t<S>1.5000000000000000</S>\n"
        "\t\t\t<Vi>-0.0000000000000000</Vi>\n"
        "\t\t\t<BMin>-1.0000000000000000</BMin>\n"
        "\t\t\t<CMin>0.5000000000000000</CMin>\n"
        "\t\t\t<BMax>0.0000000000000000</BMax>\n"
        "\t\t\t<CMax>100.0000000000000000</CMax>\n"
        "\t\t\t<id>VI_VAR_TEST_0</id>\n\t\t</item>\n"
        "\t\t<item>\n\t\t\t<title>second</title>\n";
    check(output.compare(0, prefix.size(), prefix) == 0, "exact primary item formatting");
    check(output.find("<id>VI_VAR_TEST_1_&amp;&lt;&gt;</id>\n") != std::string::npos, "escaped nonempty id");
    check(output.find("<id>VI_VAR_TEST_LAST</id>\n\t\t</item>\n\t</M>\n\t<M1>\n") != std::string::npos,
          "row order and group boundary retained");
    check(occurrences(output, "<item>") == 150 && occurrences(output, "<id>") == 150,
          "three groups each contain fifty identified items");
    check(occurrences(output, "\t<M>\n") == 1 && occurrences(output, "\t<M1>\n") == 1 &&
              occurrences(output, "\t<M2>\n") == 1,
          "one each primary group");
    check(occurrences(output, "<title>") == 150, "every row has a title element");
    check(output.size() >= 8 && output.compare(output.size() - 8, 8, "</stat>\n") == 0,
          "document ends with stat close and LF");
    check(output.find("<FH>") == std::string::npos, "unobserved auxiliary sections not synthesized");

    const std::string before = output;
    input.m1_items = nullptr;
    check(!format_primary_measurement_xml(input, output) && output == before, "null group rejected atomically");
    input.m1_items = rows.data();
    input.item_count = 48;
    check(!format_primary_measurement_xml(input, output) && output == before, "unobserved count rejected");
    input.item_count = 49;
    check(!format_primary_measurement_xml(input, output) && output == before, "mixed 49/id profile rejected");
    input.item_count = 50;
    rows[3].id = "";
    check(!format_primary_measurement_xml(input, output) && output == before, "missing id in fifty profile rejected");
    rows[3].id = "VI_VAR_TEST_3";
    rows[3].id = " \t";
    check(!format_primary_measurement_xml(input, output) && output == before, "blank id rejected");
    rows[3].id = "VI_VAR_TEST_3";
    rows[4].title = "bad\nline";
    check(!format_primary_measurement_xml(input, output) && output == before, "control title rejected");
    rows[4].title = "";
    rows[4].c_max = std::numeric_limits<float>::quiet_NaN();
    check(!format_primary_measurement_xml(input, output) && output == before, "non-finite factor rejected");
    rows[4].c_max = 0.0f;

    for (auto& row : rows) row.id = "";
    input.item_count = 49;
    check(format_primary_measurement_xml(input, output), "format observed-49-title");
    check(occurrences(output, "<item>") == 147 && occurrences(output, "<id>") == 0,
          "forty-nine profile omits ids entirely");
    check(output.find("<title>A&amp;B&lt;C&gt;</title>") != std::string::npos, "title escaping retained in 49 profile");
    return failures == 0 ? 0 : 1;
}

int batch() {
    using vibra::portable::MeasurementFactorInput;
    using vibra::portable::PrimaryMeasurementXmlInput;
    using vibra::portable::format_primary_measurement_xml;
    std::size_t count = 0;
    if (!(std::cin >> count) || count != 150) {
        std::fputs("expected three observed-50-id groups\n", stderr);
        return 2;
    }
    std::array<std::array<MeasurementFactorInput, 50>, 3> groups{};
    std::array<std::array<std::string, 50>, 3> titles, ids;
    for (std::size_t group = 0; group < groups.size(); ++group) {
        for (std::size_t i = 0; i < groups[group].size(); ++i) {
            auto& row = groups[group][i];
            if (!(std::cin >> row.mean >> row.sigma >> row.vi >> row.b_min >> row.c_min >> row.b_max >> row.c_max >> titles[group][i] >> ids[group][i])) {
                std::fputs("short measurement row\n", stderr);
                return 2;
            }
            // Batch-adapter sentinel: a single '-' transports an empty title.
            row.title = titles[group][i] == "-" ? std::string_view{} : std::string_view(titles[group][i]);
            row.id = ids[group][i];
        }
    }
    float extra = 0.0f;
    if (std::cin >> extra) {
        std::fputs("trailing row input\n", stderr);
        return 2;
    }
    PrimaryMeasurementXmlInput input{groups[0].data(), groups[1].data(), groups[2].data(), groups[0].size()};
    std::string output;
    if (!format_primary_measurement_xml(input, output)) {
        std::fputs("invalid measurement input\n", stderr);
        return 2;
    }
    std::cout.write(output.data(), static_cast<std::streamsize>(output.size()));
    if (!std::cout) {
        std::fputs("document write failed\n", stderr);
        return 2;
    }
    std::cerr << "documents=1 items=50 numeric_fields=1050\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    if (argc == 2 && std::strcmp(argv[1], "--stdin-tsv-50") == 0) return batch();
    if (argc != 1) {
        std::fputs("usage: validate_measurement_xml_export [--stdin-tsv-50]\n", stderr);
        return 2;
    }
    self_test();
    if (failures != 0) return 1;
    std::puts("PASS measurement_xml_export");
    return 0;
}
