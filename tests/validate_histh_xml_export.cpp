#include "vibra/histh_xml.hpp"

#include <cmath>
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
    using vibra::portable::HisthXmlDocumentInput;
    using vibra::portable::format_histh_xml_document;
    float n_counts[256] = {};
    float f_counts[256] = {};
    n_counts[0] = 1.0f;
    n_counts[255] = 3.0f;
    f_counts[0] = 1.0f;
    f_counts[255] = 1.0f;
    HisthXmlDocumentInput input;
    input.version = "7.10&<>";
    input.start_date = "2026&1";
    input.end_date = "2026<2>";
    input.measurement_fps = 4.5f;
    input.n_b0.counts = n_counts;
    input.n_b0.c_fps = 5.0f;
    input.n_b0.x_max_a = 255;
    input.f_b0.counts = f_counts;
    input.f_b0.c_fps = 8.0f;
    input.f_b0.x_max_a = 17;
    std::string output = "unchanged";
    check(format_histh_xml_document(input, output), "format basic document");
    const std::string prefix =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n<hist>\r\n"
        "<VER>7.10&amp;&lt;&gt;</VER>\r\n<mFPS>4.500000</mFPS>\r\n"
        "<sDATE>2026&amp;1</sDATE>\r\n<eDATE>2026&lt;2&gt;</eDATE>\r\n"
        "<BLOCK id=\"1\" name=\"VI_VAR_HIST_N_B0\">\r\n"
        "\t<cFPS>5.000000</cFPS>\r\n\t<vMax>3.000000</vMax>\r\n"
        "\t<vMin>0.000000</vMin>\r\n\t<xMax>255</xMax>\r\n"
        "\t<xMaxA>255</xMaxA>\r\n\t<M>3.750000</M>\r\n\t<S>2.165064</S>\r\n"
        "\t<D>4.687500</D>\r\n</BLOCK>\r\n"
        "<BLOCK id=\"2\" name=\"VI_VAR_HIST_F_B0\">\r\n"
        "\t<cFPS>8.000000</cFPS>\r\n\t<vMax>1.000000</vMax>\r\n"
        "\t<vMin>0.000000</vMin>\r\n\t<xMax>0</xMax>\r\n"
        "\t<xMaxA>17</xMaxA>\r\n\t<M>4.000000</M>\r\n\t<S>4.000000</S>\r\n"
        "\t<D>16.000000</D>\r\n</BLOCK>\r\n";
    check(output.compare(0, prefix.size(), prefix) == 0, "exact header and block fields");
    check(output.substr(output.size() - 9) == "</hist>\r\n", "native document ending");
    check(output.find('\n') != std::string::npos &&
              occurrences(output, "\r\n") == occurrences(output, "\n"),
          "all line endings are CRLF");
    check(occurrences(output, "<V h=\"") == 1024, "two sections times 512 samples");
    check(occurrences(output, "<V h=\"0\" n=\"") == 512, "h0 appears in both series/sections");
    check(occurrences(output, "<V h=\"1\" n=\"") == 512, "h1 appears in both series/sections");
    check(occurrences(output, "<ALIGNED>\r\n") == 1 && occurrences(output, "<UNALIGNED>\r\n") == 1,
          "two named count sections");
    const std::size_t aligned = output.find("<ALIGNED>\r\n");
    const std::size_t unaligned = output.find("<UNALIGNED>\r\n");
    check(aligned != std::string::npos && unaligned != std::string::npos && aligned < unaligned,
          "aligned precedes unaligned");
    const std::string aligned_body = output.substr(aligned + 11, unaligned - aligned - 11 - 12);
    const std::string unaligned_body = output.substr(unaligned + 13, output.size() - unaligned - 13 - 14 - 9);
    check(aligned_body == unaligned_body, "unaligned repeats aligned values byte-for-byte");
    check(output.find("<V h=\"0\" n=\"3\">0.000000</V>\r\n") != std::string::npos,
          "zero bins are emitted explicitly");
    check(output.find("<V h=\"1\" n=\"255\">1.000000</V>\r\n") != std::string::npos,
          "float values retain six decimals");

    const std::string before = output;
    input.n_b0.counts = nullptr;
    check(!format_histh_xml_document(input, output) && output == before, "null counts rejected atomically");
    input.n_b0.counts = n_counts;
    input.version = "";
    check(!format_histh_xml_document(input, output) && output == before, "empty version rejected");
    input.version = "7.0";
    input.start_date = "2026\n01";
    check(!format_histh_xml_document(input, output) && output == before, "control metadata rejected");
    input.start_date = "20260101";
    input.measurement_fps = std::numeric_limits<float>::quiet_NaN();
    check(!format_histh_xml_document(input, output) && output == before, "non-finite fps rejected");
    input.measurement_fps = 4.5f;
    input.f_b0.c_fps = 0.0f;
    check(!format_histh_xml_document(input, output) && output == before, "zero block fps rejected");
    input.f_b0.c_fps = 8.0f;
    n_counts[128] = -1.0f;
    check(!format_histh_xml_document(input, output) && output == before, "negative count rejected");
    n_counts[128] = 0.0f;
    n_counts[0] = 0.0f;
    n_counts[255] = 0.0f;
    check(!format_histh_xml_document(input, output) && output == before, "zero total mass rejected");
    input.n_b0.counts = n_counts;
    input.n_b0.x_max_a = -7;
    f_counts[128] = std::numeric_limits<float>::infinity();
    input.f_b0.counts = f_counts;
    check(!format_histh_xml_document(input, output) && output == before, "infinite count rejected");
    return failures == 0 ? 0 : 1;
}

int batch() {
    using vibra::portable::HisthXmlDocumentInput;
    using vibra::portable::format_histh_xml_document;
    std::string version, start_date, end_date;
    float measurement_fps = 0.0f;
    float n_fps = 0.0f, f_fps = 0.0f;
    int n_xmaxa = 0, f_xmaxa = 0;
    std::size_t cases = 0;
    while (std::cin >> version >> measurement_fps >> start_date >> end_date >> n_fps >> n_xmaxa >> f_fps >> f_xmaxa) {
        float n_counts[256] = {};
        float f_counts[256] = {};
        for (float& value : n_counts) {
            if (!(std::cin >> value)) {
                std::fputs("short N series\n", stderr);
                return 2;
            }
        }
        for (float& value : f_counts) {
            if (!(std::cin >> value)) {
                std::fputs("short F series\n", stderr);
                return 2;
            }
        }
        HisthXmlDocumentInput input;
        input.version = version;
        input.start_date = start_date;
        input.end_date = end_date;
        input.measurement_fps = measurement_fps;
        input.n_b0 = {n_counts, n_fps, n_xmaxa};
        input.f_b0 = {f_counts, f_fps, f_xmaxa};
        std::string output;
        if (!format_histh_xml_document(input, output)) {
            std::fputs("invalid document input\n", stderr);
            return 2;
        }
        std::cout.write(output.data(), static_cast<std::streamsize>(output.size()));
        if (!std::cout) {
            std::fputs("document write failed\n", stderr);
            return 2;
        }
        ++cases;
    }
    if (!std::cin.eof() || cases == 0) {
        std::fputs("invalid batch input\n", stderr);
        return 2;
    }
    std::cerr << "documents=" << cases << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    if (argc == 2 && std::strcmp(argv[1], "--stdin-tsv") == 0) return batch();
    if (argc != 1) {
        std::fputs("usage: validate_histh_xml_export [--stdin-tsv]\n", stderr);
        return 2;
    }
    self_test();
    if (failures != 0) return 1;
    std::puts("PASS histh_xml_export");
    return 0;
}
