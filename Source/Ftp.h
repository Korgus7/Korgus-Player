#pragma once
#include "Common.h"

namespace kp
{
// Uložené FTP pripojenie (heslo sa ukladá zašifrované cez Windows)
struct FtpConn
{
    String name, host, user, pass, dir;
    int port = 21;
    bool passive = true;
    bool tls = false;           // SSL/TLS (FTPS) – cez curl.exe vo Windows
};

struct FtpEntry { String name; bool dir = false; int64 size = 0; Time mod; };

// Spojenie cez Windows (WinINet). Jedna operácia naraz (zámok), volať z vlákna na pozadí.
class FtpSession
{
public:
    virtual ~FtpSession();
    bool connect (const FtpConn& c, String& error);
    void disconnect();
    virtual bool isConnected() const { return conn != nullptr; }
    const FtpConn& info() const { return cfg; }
    String startDir() const { return home; }
    // mobil cez USB (MTP) pouziva to iste rozhranie – MtpSession v Mtp.h
    virtual bool isMtp() const { return false; }
    virtual String displayPrefix() const { return "ftp://" + cfg.host; }

    virtual bool list (const String& dir, std::vector<FtpEntry>& out, String& error);
    virtual bool download (const String& remote, const File& local, std::atomic<bool>& cancel, std::atomic<int64>& done, String& error);
    virtual bool upload (const File& local, const String& remote, std::atomic<bool>& cancel, std::atomic<int64>& done, String& error);
    virtual bool removeFile (const String& remote);
    virtual bool removeDir (const String& remote);
    virtual bool makeDir (const String& remote);
    virtual bool rename (const String& from, const String& to);

    static String join (const String& dir, const String& name) { return (dir.endsWithChar ('/') ? dir : dir + "/") + name; }
    static String parent (const String& dir);

protected:
    FtpConn cfg;
    String home = "/";
private:
    CriticalSection lock;
    void* inet = nullptr;
    void* conn = nullptr;
    String lastError() const;
    // FTPS cez curl.exe
    bool curlRun (const StringArray& extra, const String& url, String& out, String& error, std::atomic<bool>* cancel = nullptr,
                  const File& watchFile = {}, std::atomic<int64>* done = nullptr);
    String curlUrl (const String& path, bool dir) const;
    bool curlQuote (const StringArray& cmds);
};

// Kopírovanie / presun / mazanie so serverom na pozadí (priebeh ako pri Transfer)
class FtpJob : private Thread
{
public:
    enum class Kind { Upload, Download, Delete };
    struct Item { File local; String remote; bool dir = false; int64 size = 0; };

    FtpJob (std::shared_ptr<FtpSession> s, Kind k, std::vector<Item> items, bool move);
    ~FtpJob() override;
    void start() { startThread(); }
    void cancel() { cancelled = true; }
    bool isDone() const { return finished; }
    Kind kind() const { return what; }
    bool isMove() const { return move; }
    double progress() const { return total > 0 ? (double) done.load() / (double) total.load() : 0.0; }
    int currentIndex() const { return current; }
    int count() const { return numFiles; }
    int completedCount() const { return completed; }
    int64 bytesDone() const { return done.load(); }
    int64 bytesTotal() const { return total.load(); }
    double fileProgress() const { const auto s = curSize.load(); return s > 0 ? jlimit (0.0, 1.0, (double) (done.load() - fileStart.load()) / (double) s) : 0.0; }
    void currentNames (String& from, String& to) const { const ScopedLock sl (nameLock); from = curFrom; to = curTo; }
    bool wasCancelled() const { return cancelled; }
    String error;

private:
    void run() override;
    struct Op { File local; String remote; bool dir; int64 size; };
    void planUpload (const File& local, const String& remote, std::vector<Op>& ops);
    void planDownload (const String& remote, const File& local, std::vector<Op>& ops);
    void planDelete (const String& remote, bool dir, std::vector<Op>& ops);

    std::shared_ptr<FtpSession> session;
    Kind what;
    std::vector<Item> items;
    bool move;
    std::atomic<int64> total { 0 }, done { 0 };
    std::atomic<int> current { 0 }, numFiles { 0 }, completed { 0 };
    std::atomic<bool> cancelled { false }, finished { false };
    std::atomic<int64> fileStart { 0 }, curSize { 0 };
    CriticalSection nameLock;
    String curFrom, curTo;
    void setCurrent (const String& f, const String& t, int64 size) { const ScopedLock sl (nameLock); curFrom = f; curTo = t; fileStart = done.load(); curSize = size; }
};

namespace ftpstore
{
    std::vector<FtpConn> load (PropertiesFile& s);
    void save (PropertiesFile& s, const std::vector<FtpConn>& v);
    bool exportTo (const File& f, const std::vector<FtpConn>& v, const String& password);
    bool importFrom (const File& f, const String& password, std::vector<FtpConn>& out);
    String protectText (const String& s);      // zašifrovanie cez Windows (aj heslá kamier)
    String unprotectText (const String& s);
}

// malé tlačidlo ako v TC: biele s tenkým rámikom, hlavné má modrý rámik
class TcButton : public Button
{
public:
    explicit TcButton (bool isDefault = false) : Button ({}), def (isDefault) {}
    void paintButton (Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (down ? col::accent : (over ? col::accent.withAlpha (0.45f) : (col::light ? Colours::white : col::docBg)));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (def ? (col::light ? Colour (0xff2f5384) : Colour (0xff6d93c9)) : col::line);
        g.drawRoundedRectangle (r, 3.0f, def ? 1.4f : 1.0f);
        g.setColour (isEnabled() ? col::text : col::textDim);
        g.setFont (FontOptions (12.5f));
        g.drawText (getButtonText(), getLocalBounds(), Justification::centred, true);
    }
private:
    bool def;
};

// krížik na zatvorenie vyskakovacieho okna (namiesto tlačidla Zavrieť)
class CloseX : public Button
{
public:
    CloseX() : Button ("close") { setTooltip (tr ("Zavrieť (Esc)")); setWantsKeyboardFocus (false); }
    void paintButton (Graphics& g, bool over, bool down) override
    {
        auto x = getLocalBounds().toFloat();
        if (over || down) { g.setColour (down ? col::accent : col::panelHi); g.fillRoundedRectangle (x, 3.0f); }
        g.setColour (col::text.withAlpha (0.8f));
        auto c = x.withSizeKeepingCentre (10.0f, 10.0f);
        g.drawLine ({ c.getTopLeft(), c.getBottomRight() }, 1.3f);
        g.drawLine ({ c.getBottomLeft(), c.getTopRight() }, 1.3f);
    }
};

// po zmene šírky AlertWindow dať tlačidlá a textové polia znova do stredu (JUCE ich pri setSize neposunie)
inline void kcCentreAlert (AlertWindow& w)
{
    int total = 0, n = 0;
    for (int i = 0; i < w.getNumButtons(); ++i) if (auto* b = w.getButton (i)) { total += b->getWidth(); ++n; }
    if (n > 0)
    {
        const int gap = 8;
        int x = (w.getWidth() - total - gap * (n - 1)) / 2;
        for (int i = 0; i < w.getNumButtons(); ++i)
            if (auto* b = w.getButton (i)) { b->setTopLeftPosition (x, b->getY()); x += b->getWidth() + gap; }
    }
    for (auto* c : w.getChildren())
        if (dynamic_cast<TextEditor*> (c) != nullptr || dynamic_cast<ComboBox*> (c) != nullptr)
            c->setTopLeftPosition ((w.getWidth() - c->getWidth()) / 2, c->getY());
}

// spoločný podklad vyskakovacieho okna: tieň, bledé pozadie, tenký rámik (komponent má okraj kcPopupM na tieň)
constexpr int kcPopupM = 16;
inline void kcPaintPopup (Graphics& g, juce::Rectangle<int> card)
{
    DropShadow (Colours::black.withAlpha (col::light ? 0.22f : 0.5f), 14, { 0, 4 }).drawForRectangle (g, card);
    g.setColour (col::light ? Colour (0xfff6f8fb) : Colour (0xff222a35));
    g.fillRect (card);
    g.setColour (col::line);
    g.drawRect (card, 1);
}

// Okno so zoznamom pripojení (Ctrl+F) – menšie, s tieňom a krížikom
class FtpManager : public Component, private ListBoxModel
{
public:
    FtpManager (PropertiesFile& s);
    std::function<void (const FtpConn&)> onConnect;
    std::function<void()> onClose;
    void paint (Graphics& g) override;
    void resized() override;
    bool keyPressed (const KeyPress& key) override;
    void mouseMove (const MouseEvent& e) override;
    void mouseExit (const MouseEvent&) override;
    void mouseUp (const MouseEvent& e) override;
    void setStatus (const String& text, bool isError);   // pripájanie / chyba priamo v paneli
    static constexpr int M = 16;                          // okraj na tieň
    static int preferredWidth()  { return 470 + 2 * M; }
    static int preferredHeight() { return 300 + 2 * M; }

private:
    PropertiesFile& settings;
    std::vector<FtpConn> conns;
    ListBox list { {}, this };
    TcButton connectB { true }, newB, editB, delB, exportB, importB;
    String status;
    bool statusErr = false, closeHover = false;
    juce::Rectangle<int> cardRect() const { return getLocalBounds().reduced (M); }
    juce::Rectangle<int> closeRect() const { auto c = cardRect(); return { c.getRight() - 32, c.getY() + 4, 28, 28 }; }
    std::unique_ptr<Component> editor;
    std::unique_ptr<AlertWindow> askWin;
    std::unique_ptr<FileChooser> chooser;
    int getNumRows() override { return (int) conns.size(); }
    void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override;
    void listBoxItemDoubleClicked (int, const MouseEvent&) override { doConnect(); }
    void returnKeyPressed (int) override { doConnect(); }
    void doConnect();
    void edit (int index);
    void remove();
    void doExport();
    void doImport();
    void askPassword (const String& title, std::function<void (String)> done);
    void store();
};
}
