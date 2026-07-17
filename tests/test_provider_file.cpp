// Coverage: FileProvider — default KEY=VALUE parser, initial load + full
// snapshot semantics, reload(), background watch firing on change, clean dtor
// join while watching, malformed line routed to error callback (watcher
// survives).

#include <atomic>
#include <chrono>
#include <cstdio>
#include <file/FileProvider.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>
#include <thread>
#include <vector>

using namespace paramreg;

namespace {

// A unique temp path per test, under the system temp dir. Uses
// std::filesystem so it is correct on Windows (%TEMP%) as well as POSIX
// (/tmp or $TMPDIR) — a hard-coded "/tmp" fallback does not exist on Windows.
std::string temp_path(const char* tag) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path();
    const std::filesystem::path file = dir / (std::string("paramreg_file_test_") + tag + ".conf");
    return file.string();
}

void write_file(const std::string& path, const std::string& contents) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << contents;
    out.flush();
}

} // namespace

TEST(file_default_parser_kv_comments_blanks) {
    auto parser = FileProvider::default_parser();
    const std::string contents =
        "# a comment\n"
        "host = example.com\n"
        "\n"
        "  port=8080  \n"
        "   # indented comment\n"
        "no_equals_line\n"
        "empty_value=\n";
    auto pairs = parser(contents);
    REQUIRE(pairs.size() == 3);
    CHECK_EQ(pairs[0].first, std::string("host"));
    CHECK_EQ(pairs[0].second, std::string("example.com"));
    CHECK_EQ(pairs[1].first, std::string("port"));
    CHECK_EQ(pairs[1].second, std::string("8080"));
    CHECK_EQ(pairs[2].first, std::string("empty_value"));
    CHECK_EQ(pairs[2].second, std::string(""));
}

TEST(file_start_loads_and_applies_full) {
    const std::string path = temp_path("start");
    write_file(path, "host=a.example\nport=9000\n");

    Registry reg;
    auto host = reg.declare<std::string>("host", std::string("localhost"));
    auto port = reg.declare<int>("port", 80);
    auto extra = reg.declare<int>("extra", 7);

    // Pre-set extra so full=true resets it (absent from file).
    RawUpdate pre;
    pre.values.emplace_back("extra", "77");
    reg.applyRaw(pre);
    CHECK_EQ(extra.get(), 77);

    auto prov = std::make_shared<FileProvider>(path);
    reg.attach(prov);

    CHECK_EQ(host.get(), std::string("a.example"));
    CHECK_EQ(port.get(), 9000);
    CHECK_EQ(extra.get(), 7); // reset to default by full snapshot

    prov->stop();
    std::remove(path.c_str());
}

TEST(file_reload_rereads) {
    const std::string path = temp_path("reload");
    write_file(path, "val=1\n");

    Registry reg;
    auto val = reg.declare<int>("val", 0);
    auto prov = std::make_shared<FileProvider>(path);
    reg.attach(prov);
    CHECK_EQ(val.get(), 1);

    write_file(path, "val=42\n");
    prov->reload();
    CHECK_EQ(val.get(), 42);

    prov->stop();
    std::remove(path.c_str());
}

TEST(file_watch_fires_on_change) {
    const std::string path = temp_path("watch");
    write_file(path, "w=1\n");

    Registry reg;
    auto w = reg.declare<int>("w", 0);

    FileProvider::Options opts;
    opts.watch = true;
    opts.poll_interval = std::chrono::milliseconds(20);
    auto prov = std::make_shared<FileProvider>(path, FileProvider::default_parser(), opts);
    reg.attach(prov);
    CHECK_EQ(w.get(), 1);

    // Change content. mtime may be coarse (1s) on some filesystems; the watch
    // detects change via mtime, so bump content and busy-wait up to ~2.5s. To
    // guarantee an mtime tick even on 1s-resolution filesystems, sleep >1s
    // before rewriting.
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    write_file(path, "w=2\n");

    bool observed = false;
    for (int i = 0; i < 250; ++i) {
        if (w.get() == 2) {
            observed = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(observed);

    prov->stop(); // joins cleanly
    std::remove(path.c_str());
}

TEST(file_dtor_while_watching_joins) {
    const std::string path = temp_path("dtor");
    write_file(path, "d=1\n");

    Registry reg;
    auto d = reg.declare<int>("d", 0);
    {
        FileProvider::Options opts;
        opts.watch = true;
        opts.poll_interval = std::chrono::milliseconds(20);
        auto prov = std::make_shared<FileProvider>(path, FileProvider::default_parser(), opts);
        reg.attach(prov);
        CHECK_EQ(d.get(), 1);
        // Leave scope without explicit stop(): dtor must join cleanly.
    }
    CHECK(true); // reached here => no hang/crash
    std::remove(path.c_str());
}

TEST(file_malformed_routed_to_error_callback) {
    const std::string path = temp_path("err");
    write_file(path, "ok=1\n");

    Registry reg;
    auto ok = reg.declare<int>("ok", 0);

    std::atomic<int> errors{0};
    // Parser that throws on any line containing "BAD".
    FileParser strict =
        [](const std::string& contents) -> std::vector<std::pair<std::string, std::string>> {
        if (contents.find("BAD") != std::string::npos) {
            throw std::runtime_error("bad content");
        }
        return FileProvider::default_parser()(contents);
    };

    FileProvider::Options opts;
    opts.watch = true;
    opts.poll_interval = std::chrono::milliseconds(20);
    auto prov = std::make_shared<FileProvider>(path, strict, opts);
    prov->set_error_callback([&errors](const std::string&) { errors.fetch_add(1); });
    reg.attach(prov);
    CHECK_EQ(ok.get(), 1);

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    write_file(path, "BAD LINE\n");

    bool got_error = false;
    for (int i = 0; i < 250; ++i) {
        if (errors.load() > 0) {
            got_error = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(got_error);
    CHECK_EQ(ok.get(), 1); // value unchanged; watcher survived the bad edit

    // Watcher still alive: a good edit still applies.
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    write_file(path, "ok=5\n");
    bool recovered = false;
    for (int i = 0; i < 250; ++i) {
        if (ok.get() == 5) {
            recovered = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(recovered);

    prov->stop();
    std::remove(path.c_str());
}

PARAMREG_TEST_MAIN()
