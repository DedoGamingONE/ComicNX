#include "fs.hpp"
#include "thumb_policy.hpp"

namespace fs{
    u64 getFreeSpace() {
        s64 space = 0;
        // libnx: fsdevGetDefaultFileSystem() was replaced by fsdevGetDeviceFileSystem(name);
        // the app's default device was sdmc. fsFsGetFreeSpace now writes to an s64.
        fsFsGetFreeSpace(fsdevGetDeviceFileSystem("sdmc"), "/", &space);
        return space;
    }
    std::vector<std::string> listDirectory(std::string path) {
        std::vector<std::string> itemList = {};
        DIR* dir;
        struct dirent* ent;
        dir = opendir(path.c_str());
        while((ent = readdir(dir))){
            itemList.push_back(ent->d_name);
        }
        closedir(dir);
        return itemList;
    }
    // https://github.com/AtlasNX/Kosmos-Updater/blob/master/source/FileManager.cpp#L34
    bool writeFile(std::string filename, std::string data) {
        deleteFile(filename);

        FILE * file = fopen(filename.c_str(), "wb");
        if (!file) {
            return false;
        }

        size_t result = fwrite(data.c_str(), sizeof(char), data.size(), file);

        fflush(file);
        fclose(file);

        return (result == data.size());
    }
    // https://github.com/AtlasNX/Kosmos-Updater/blob/master/source/FileManager.cpp#L50
    bool deleteFile(std::string filename) {
        if (fileExists(filename)) {
            return remove(filename.c_str()) == 0;
        }

        return false;
    }
    // G5 (t_41a1cfee): atomic rename (manifest commit tmp+rename; page
    // streaming <page>.part -> cache slot). Same-filesystem rename on
    // sdmc is atomic under devkitA64 newlib.
    bool renameFile(std::string from, std::string to) {
        return rename(from.c_str(), to.c_str()) == 0;
    }
    bool imageCacheFilePresent(std::string filename) {
        FILE * file = fopen(filename.c_str(), "rb");
        if (!file) return false;
        char head[12];
        size_t count = fread(head, 1, sizeof(head), file);
        fclose(file);
        return thumbpolicy::hasImageMagic(std::string(head, count));
    }
    // https://github.com/AtlasNX/Kosmos-Updater/blob/master/source/FileManager.cpp#L58
    bool fileExists(std::string filename) {
        FILE * file = fopen(filename.c_str(), "r");

        if (file) {
            fflush(file);
            fclose(file);
            return true;
        }

        return false;
    }
    // http://stackoverflow.com/a/11366985
    bool mkpath(std::string path) {
        bool bSuccess = false;
        int nRC = ::mkdir( path.c_str(), 0775 );
        if( nRC == -1 )
        {
            switch(errno)
            {
                case ENOENT:
                    //parent didn't exist, try to create it
                    if( mkpath( path.substr(0, path.find_last_of('/')) ) )
                        //Now, try to create again.
                        bSuccess = 0 == ::mkdir( path.c_str(), 0775 );
                    else
                        bSuccess = false;
                    break;
                case EEXIST:
                    //Done!
                    bSuccess = true;
                    break;
                default:
                    bSuccess = false;
                    break;
            }
        }
        else
            bSuccess = true;
        return bSuccess;
    }

    std::string getSuffix(int fType) {
        return model::FTypeStrings[fType];
    }

    std::string getFlagPath(int cLang) {
        // v2 list items carry no tags, so language stays UNKNOWN (=4, outside
        // CLangStrings) until the lazy detail fetch fills it. Keep the index
        // in range; the grid never renders a flag for UNKNOWN-language items
        // (RichMenu::OnRender guards on language != UNKNOWN). The C8 branch
        // carried an equivalent guard falling back to US; the C11 side wins —
        // the fallback value is never rendered for UNKNOWN either way.
        if(cLang < 0 || cLang >= (int)(sizeof(model::CLangStrings)/sizeof(model::CLangStrings[0])))
            cLang = 0;
        return "romfs:/" + model::CLangStrings[cLang] + ".png";
    }
}