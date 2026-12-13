#pragma once

#include <switch.h>
#include <string>
#include <vector>
#include <dirent.h>
#include <stdio.h>
#include "model.hpp"
namespace fs{
    u64 getFreeSpace();
    std::string getHumanReadableBytes(u64);
    std::vector<std::string> listDirectory(std::string);
    bool writeFile(std::string filename, std::string data);
    bool deleteFile(std::string filename);
    // G5 (t_41a1cfee): atomic rename - the download manager's manifest
    // commit (tmp + rename) and page streaming (<page>.part -> cache slot)
    // both go through it. POSIX rename within one filesystem (sdmc).
    bool renameFile(std::string from, std::string to);
    bool fileExists(std::string filename);
    // Image cache probe: a path is present only when its header has a
    // supported image signature, not merely when an empty/error file exists.
    bool imageCacheFilePresent(std::string filename);
    bool mkpath(std::string path);
    std::string getSuffix(int fType);
    std::string getFlagPath(int cLang);
}