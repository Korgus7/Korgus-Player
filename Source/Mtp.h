#pragma once
#include "Ftp.h"

namespace kp
{
// Mobil / fotoaparat cez USB (MTP) – cez Windows Shell, rovnako ako ho vidi Prieskumnik.
// Spravanie ako FTP spojenie: Commander ho prehliada, F5 kopiruje oboma smermi, F8 maze.
namespace mtp
{
    struct Device { String name, parsing; MemoryBlock pidl; };   // pidl: spolahlive pre WPD (parsing nazov z mobilu casto nejde otvorit)
    const std::vector<Device>& devices();   // posledny zoznam (bez cakania)
    bool refresh();                         // znova zisti pripojene zariadenia, true = zmena
}

class MtpSession : public FtpSession
{
public:
    explicit MtpSession (const mtp::Device& d) : dev (d) { cfg.name = d.name; cfg.host = d.name; home = "/"; }
    bool isMtp() const override { return true; }
    bool isConnected() const override { return true; }
    String displayPrefix() const override { return dev.name + ":"; }
    const mtp::Device& device() const { return dev; }

    bool list (const String& dir, std::vector<FtpEntry>& out, String& error) override;
    bool download (const String& remote, const File& local, std::atomic<bool>& cancel, std::atomic<int64>& done, String& error) override;
    bool upload (const File& local, const String& remote, std::atomic<bool>& cancel, std::atomic<int64>& done, String& error) override;
    bool removeFile (const String& remote) override;
    bool removeDir (const String& remote) override;
    bool makeDir (const String& remote) override;
    bool rename (const String& from, const String& to) override;

private:
    mtp::Device dev;
    CriticalSection lock;
    std::map<String, MemoryBlock> paths;   // "/Interné úložisko/DCIM" -> PIDL
    MemoryBlock resolve (const String& path);   // prazdne = nenajdene
    void forget (const String& dir);
};
}
