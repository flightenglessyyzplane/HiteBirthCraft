#pragma once

#include "core/archive.hpp"
#include "core/tasks.hpp"
#include "core/world_import.hpp"
#include <future>

namespace hbc {
inline void TestWorldImport(void (*check)(bool, const std::string&, const std::string&)) {
    const auto temp = fs::temp_directory_path() / ("hbc-world-" + RandomHex(8));
    const auto game = temp / "game";
    const auto archive = temp / U8Path("测试地图.zip");
    fs::create_directories(temp);
    try {
        auto pack = [&](std::initializer_list<std::string> names) {
            ZipWriter zip;
            if (!zip.Open(archive)) throw std::runtime_error("open ZIP");
            for (const auto& name : names)
                if (!zip.AddText(name, "data")) throw std::runtime_error("add ZIP entry");
            zip.Close();
        };
        auto rejected = [&](const std::string& name = "bad") {
            try { ImportWorldZip(archive, game, name); }
            catch (const AppError&) { return true; }
            return false;
        };
        pack({"说明.txt", "__MACOSX/level.dat", "包装/世界/level.dat", "包装/世界/region/区块.mca", "包装/世界/.DS_Store", "包装/世界/._level.dat"});
        auto result = ImportWorldZip(archive, game, "");
        auto world = game / "saves" / U8Path("世界");
        check(result.at("name") == "世界" && result.at("path") == PathUtf8(world) &&
              ReadText(world / U8Path("region/区块.mca")) == "data" && !fs::exists(world / ".DS_Store") &&
              !fs::exists(world / "._level.dat") && !fs::exists(world / U8Path("说明.txt")), "world nested UTF-8 and metadata", "");
        WriteTextAtomic(world / "level.dat", "original");
        pack({"level.dat", "data/foo"});
        auto duplicate = ImportWorldZip(archive, game, "世界");
        check(duplicate.at("name") != "世界" && ReadText(world / "level.dat") == "original" &&
              ReadText(U8Path(duplicate.at("path").get<std::string>()) / "level.dat") == "data", "world root ZIP never replaces save", "");
        check(rejected("../outside") && rejected("AUX.txt") && rejected("file:ads"), "world rejects unsafe destination", "");
        pack({"foo/level.dat", "bar/level.dat"});
        check(rejected(), "world rejects multiple saves", "");
        pack({"readme.txt", "__MACOSX/level.dat"});
        check(rejected(), "world requires level.dat", "");
        for (const auto& unsafe : {"../escape", "a/../../escape", "a/b:stream", "COM1.txt", "a./b", "a//b", "region", "Region/b", "region/a"}) {
            pack({"level.dat", "region/a", unsafe});
            check(rejected() && !fs::exists(game / "saves" / "bad"), "world rejects unsafe entry", unsafe);
        }
        ZipWriter zip;
        zip.Open(archive);
        zip.AddText("level.dat", "data");
        zip.AddText("large", std::string(3 * 1024 * 1024, '0'));
        zip.Close();
        check(rejected(), "world rejects abnormal compression ratio", "");
        pack({"level.dat", "data/broken"});
        {
            std::promise<void> cancelled;
            TaskManager tasks({}, 1);
            tasks.SetEmitter([&](const std::string&, const Json& task) {
                if (task.value("status", "") == "running" && task.value("bytesDone", 0) > 0)
                    tasks.Cancel(task.at("id").get<std::string>());
                if (task.value("status", "") == "cancelled") cancelled.set_value();
            });
            auto id = tasks.Start("world", "cancel", [&](TaskContext& ctx) {
                ImportWorldZip(archive, game, "cancelled", &ctx);
            });
            check(cancelled.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready &&
                  tasks.Get(id).value("status", "") == "cancelled" &&
                  !fs::exists(game / "saves" / "cancelled"), "world cancel before commit", "");
        }
        auto bytes = ReadBytes(archive).value();
        auto linked = bytes;
        for (size_t i = 0; i + 46 < bytes.size(); ++i) {
            if (bytes[i] == 'P' && bytes[i+1] == 'K' && bytes[i+2] == 1 && bytes[i+3] == 2) {
                bytes[i+16] ^= 1; // central CRC
                linked[i+41] = 0xA0; // Unix S_IFLNK in external attributes
            }
        }
        WriteBytesAtomic(archive, linked.data(), linked.size());
        check(rejected(), "world rejects symbolic links", "");
        WriteBytesAtomic(archive, bytes.data(), bytes.size());
        bool clean = rejected() && !fs::exists(game / "saves" / "bad");
        for (const auto& item : fs::directory_iterator(game)) clean &= item.path().filename() == "saves";
        check(clean, "world CRC failure rolls back staging", "");
    } catch (const std::exception& e) { check(false, "world import", e.what()); }
    RemoveTreeQuiet(temp);
}
} // namespace hbc
