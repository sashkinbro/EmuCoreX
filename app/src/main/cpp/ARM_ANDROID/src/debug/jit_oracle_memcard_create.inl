// SPDX-FileCopyrightText: 2027 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

// Suite memcard-create: a new memory card is made whole, and never in the place of a file that is there.

static void MemcardCreateTests()
{
    const std::string before = EmuFolders::MemoryCards;
    const std::string dir = Path::Combine(FileSystem::GetWorkingDirectory(), "memcard-create");
    FileSystem::RecursiveDeleteDirectory(dir.c_str());
    FileSystem::CreateDirectoryPath(dir.c_str(), false);
    EmuFolders::MemoryCards = dir;
    const auto path = [&](const char* name) { return Path::Combine(dir, name); };
    const auto make = [](const char* name, MemoryCardType type) {
        return FileMcd_CreateNewCard(name, type, type == MemoryCardType::File ? MemoryCardFileType::PS2_8MB : MemoryCardFileType::Unknown);
    };

    Check(make("New.ps2", MemoryCardType::File) && FileSystem::GetPathFileSize(path("New.ps2").c_str()) == 8 * 1024 * 1056, "memcard-create a new 8 MB card is whole");
    const auto info = FileMcd_GetCardInfo("New.ps2");
    Check(info.has_value() && info->type == MemoryCardType::File && info->file_type == MemoryCardFileType::PS2_8MB, "memcard-create a new card is recognised");

    // a card with saves, one of a size nobody knows (a copy broken off), and an empty file
    std::string saves(8 * 1024 * 1056, '\x5a');
    const struct { const char* name; std::string data; } files[] = {{"Saves.ps2", saves}, {"Broken.ps2", saves.substr(0, 777777)}, {"Empty.ps2", {}}};
    for (const auto& f : files)
    {
        FileSystem::WriteStringToFile(path(f.name).c_str(), f.data);
        for (const MemoryCardType type : {MemoryCardType::File, MemoryCardType::Folder})
            Check(!make(f.name, type) && FileSystem::ReadFileToString(path(f.name).c_str()).value_or("?") == f.data, "memcard-create an existing file is left as it is");
    }

    // a folder card, and a folder that only looks like one
    Check(make("Folder.ps2", MemoryCardType::Folder), "memcard-create a new folder card");
    const std::string save = Path::Combine(path("Folder.ps2"), "save.bin"), block = Path::Combine(path("Folder.ps2"), "_pcsx2_superblock");
    FileSystem::WriteStringToFile(save.c_str(), "mine");
    FileSystem::WriteStringToFile(block.c_str(), "block");
    for (const MemoryCardType type : {MemoryCardType::File, MemoryCardType::Folder})
        Check(!make("Folder.ps2", type) && FileSystem::ReadFileToString(save.c_str()).value_or("?") == "mine" && FileSystem::ReadFileToString(block.c_str()).value_or("?") == "block",
            "memcard-create an existing folder card is left as it is");

    EmuFolders::MemoryCards = before;
    FileSystem::RecursiveDeleteDirectory(dir.c_str());
}
