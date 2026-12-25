// SPDX-License-Identifier: MIT

#pragma once

#include "kobobookscontroller.h"
#include "base/eventloop.h"
#include "base/i18n.h"
#include "base/text.h"

#include <map>
#include <set>
#include <string>
#include <vector>
#include "kobomounter.h"
#include "kobosyncrunner.h"
#include "parentallock.h"
#include "shelfeditcontroller.h"
#include "shelfdatabase.h"
#include "shelflibrary.h"
#include "shelfscanner.h"
#include "syncexecutor.h"
#include "komgaclient.h"
#include "selectionresolver.h"
#include "rowlist.h"

#include <memory>

namespace Kobold
{

class ApiKeyStore;
class HttpClient;
class Runner;
class SelectionStore;
class SyncRunner;
class Settings;
class ThumbnailCache;

// State and actions of the application (SPEC-APP.md §3), on the event loop's thread. Every rule comes
// from the core and services libraries; this class only adapts them to list models.
class AppController
{
public:
    AppController(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient);
    ~AppController();

    ThumbnailCache *thumbnails() const;

    // Reads the API key from the keychain and connects; also lists the Kobos.
    void start();
    // Connects with this key without reading the keychain (tests, and after saving a key).
    void connectWithKey(const std::string &apiKey);

    std::string komgaState() const;
    std::string komgaMessage() const;
    std::string komgaUrl() const;
    std::string userEmail() const;

    const RowList &kobos() const;
    std::string currentKobo() const;
    void setCurrentKobo(const std::string &serial);
    std::string currentKoboName() const;
    bool currentKoboConnected() const;
    void reloadKobos();

    bool currentKoboSyncInstalled() const;
    std::string currentKoboSyncMessage() const;
    std::string currentKoboSyncFix() const;
    bool koboSyncBusy() const;
    std::string koboSyncResult() const;
    bool koboSyncResultOk() const;
    // action: "install", "uninstall", "reinstall", "changeKey" or "reset".
    void runKoboSync(const std::string &serial, const std::string &action);
    // Answers komgaCredentialsNeeded(); the password is used once and not kept.
    void provideKomgaCredentials(const std::string &email, const std::string &password);
    void cancelKomgaCredentials();

    const RowList &libraries() const;
    std::string libraryFilter() const;
    void setLibraryFilter(const std::string &libraryId);
    std::string seriesSearch() const;
    void setSeriesSearch(const std::string &text);
    bool multipleLibraries() const;
    bool libraryLoading() const;
    const RowList &series() const;
    const RowList &collections() const;
    const RowList &readLists() const;
    void reloadLibrary();

    const RowList &sidebar() const;
    void toggleSection(const std::string &sectionId);

    const RowList &books() const;
    Json currentItem() const;
    bool booksLoading() const;
    // kind: "series", "collection" or "readlist".
    void openItem(const std::string &kind, const std::string &id);
    void openSeries(const std::string &seriesId);
    // Follows or stops following what the center pane shows; returns an error message.
    std::string setCurrentItemFollowed(bool followed, const std::string &volumes = std::string());

    // Selection of the current Kobo. Each returns an error message, empty on success.
    std::string setSeriesFollowed(const std::string &seriesId, bool followed, const std::string &volumes = std::string());
    std::string setBookSelected(const std::string &bookId, bool selected);
    std::string setCollectionFollowed(const std::string &collectionId, bool followed);
    std::string setReadListFollowed(const std::string &readListId, bool followed);
    // kind: "series", "collection", "readlist" or "book".
    std::string removeFromSelection(const std::string &kind, const std::string &id);
    // Error message for an invalid volume range, empty when valid (empty text is valid).
    static std::string checkVolumes(const std::string &volumes);

    const RowList &selectionGroups() const;
    const RowList &selectionBooks() const;
    const RowList &localFiles() const;
    // Adds files chosen in a file dialog; returns an error message, empty on success.
    std::string addLocalFiles(const StringList &files);
    std::string removeLocalFile(const std::string &path);
    int selectionCount() const;
    std::string selectionError() const;

    bool busy() const;
    std::string operationTitle() const
    {
        return m_operationTitle;
    }
    // How many operations were started: tells one that ended at once from the one before.
    int operationNumber() const
    {
        return m_operationNumber;
    }
    std::string currentStep() const
    {
        return m_currentStep;
    }
    std::string currentPhase() const
    {
        return m_currentPhase;
    }
    std::string currentBook() const
    {
        return m_currentBook;
    }
    int progressDone() const
    {
        return m_progressDone;
    }
    int progressTotal() const
    {
        return m_progressTotal;
    }
    const RowList &log() const;
    StringList failures() const;
    int lastExitCode() const;
    bool lastSyncWrote() const;
    void sync(bool dryRun);
    void syncAll(bool dryRun);
    void pullProgress(bool dryRun);

    const RowList &diagnostics() const;
    bool diagnosticsRunning() const;
    void runDiagnostics();

    // Settings. Each returns an error message, empty on success.
    std::string setKomgaUrl(const std::string &url);
    // Checks the key against Komga, stores it unless refused; result in apiKeyResult().
    void checkAndSaveApiKey(const std::string &apiKey);
    std::string renameKobo(const std::string &serial, const std::string &name);
    // Back up the Kobo's database before each sync (SPEC-KOBO-BOOKS.md §4).
    void setBackupBeforeSync(const std::string &serial, bool backup);
    KoboBooksController *koboBooks() const
    {
        return m_koboBooks.get();
    }
    ShelfEditController *shelfEditor() const
    {
        return m_shelfEditor.get();
    }
    std::string coverStamp() const
    {
        return m_coverStamp == 0 ? std::string() : std::to_string(m_coverStamp);
    }
    // Adult series titles while parental control hides them, for the books of a Kobo.
    KoboBooksAdultFilter koboBooksAdultFilter() const;
    // An empty profile restores the automatic choice from the model.
    void setComicProfile(const std::string &serial, const std::string &profile);

    std::int64_t coverCacheSize() const;
    void clearCoverCache();

    std::string appIcon() const;
    void setAppIcon(const std::string &icon);
    StringList appIcons() const;
    std::string appIconPath(const std::string &icon) const;
    // The folder that holds the pictures of the icons.
    void setIconsFolder(const std::string &folder)
    {
        m_iconsFolder = folder;
    }

    bool parentalEnabled() const;
    bool parentalLocked() const;
    int parentalAgeLimit() const;
    StringList parentalKeywords() const;
    int parentalAutoLockMinutes() const;
    int hiddenSelectionCount() const;
    Rows komgaGenres() const;
    // Each answers with parentalResult(ok, message).
    void unlockParental(const std::string &pin);
    void enableParental(const std::string &pin);
    void disableParental(const std::string &pin);
    void lockParental();
    // The user did something: counts as activity for the inactivity lock.
    void touch();
    // Returns an error message, empty on success.
    std::string setParentalRules(int ageLimit, const StringList &keywords);
    void setParentalAutoLockMinutes(int minutes);
    void loadKomgaGenres();
    bool currentKoboMountable() const;
    // Kobos plugged in but never seen mounted: their name is not known yet.
    int unknownUnmountedCount() const;
    bool ejectAfterSync() const;
    void setEjectAfterSync(bool eject);
    bool seriesOnConnect() const;
    void setSeriesOnConnect(bool on);
    bool showSeriesSteps() const
    {
        return m_settings->showSeriesSteps();
    }
    void setShowSeriesSteps(bool show);
    bool lastDryRun() const
    {
        return m_lastDryRun;
    }
    int lastSeriesPending() const
    {
        return m_lastSeriesPending;
    }
    // Mounts the current Kobo, or with an empty serial the first unknown one; answers with
    // mountResult(ok, message).
    void mountKobo(const std::string &serial);
    // Ejects the current Kobo; answers with mountResult(ok, message).
    void ejectCurrentKobo();
    void ejectKobo(const std::string &serial);
    // Tests use a fake; nullptr goes back to Solid.
    void setVolumeBackend(VolumeBackend *backend);

    const RowList &shelves() const;
    bool hasShelves() const;
    bool shelfScanning() const;
    std::string shelfScanStatus() const;
    // Each returns an error message, empty on success; adding a shelf scans it.
    std::string addShelf(const std::string &name, const std::string &path);
    // Creates the Kobold Library in the documents folder (SPEC-SHELF.md §2.1); returns an error.
    std::string createKoboldLibrary();
    // The books of a shelf series, for editing every volume at once.
    StringList seriesBookIds(const std::string &seriesId) const;
    std::string koboldLibraryParent() const;
    std::string renameShelf(std::int64_t shelfId, const std::string &name);
    void removeShelf(std::int64_t shelfId);
    // Scans one shelf, or every shelf with -1.
    void scanShelf(std::int64_t shelfId);
    // Tests use their own shelf database.
    void setShelfDatabase(std::unique_ptr<ShelfDatabase> database);

    Rows removalQuestions() const;
    const RowList &keptBooks() const;
    // answers: book id → true to remove; a missing answer takes the default.
    void answerRemovals(const std::map<std::string, bool> &answers);
    void cancelRemovals();
    // Returns an error message, empty on success.
    std::string removeKeptBook(const std::string &bookId);

    // Tests keep the PIN in memory instead of the keychain.
    void setParentalPinStore(std::unique_ptr<ApiKeyStore> pinStore);
    // Names left out of operation output while locked.
    HiddenContent hiddenContent() const;
    StringList comicProfiles() const;

    // Signals.
    Signal<> komgaChanged;
    Signal<> currentKoboChanged;
    Signal<> filtersChanged;
    Signal<> libraryChanged;
    Signal<> currentItemChanged;
    Signal<> selectionChanged;
    Signal<> busyChanged;
    Signal<> coverStampChanged;
    Signal<> progressChanged;
    Signal<> diagnosticsChanged;
    Signal<> coverCacheChanged;
    Signal<> koboSyncChanged;
    Signal<> appIconChanged;
    Signal<> parentalChanged;
    Signal<bool, const std::string &> parentalResult;
    // A sync waits for answers to removalQuestions.
    Signal<> removalsToConfirm;
    Signal<> shelvesChanged;
    Signal<bool, const std::string &> mountResult;
    // After setting the series on a Kobo's connection: what to tell the user.
    Signal<bool, const std::string &> seriesSetOnConnect;
    // Komga refused to create a key with the API key: ask for the email and password.
    Signal<> komgaCredentialsNeeded;
    Signal<bool, const std::string &> apiKeyResult;

private:
    void setKomgaState(const std::string &state, const std::string &message);
    void reloadSelection();
    void refreshViews();
    void rebuildSeries();
    void rebuildGroups();
    void rebuildBooks();
    void rebuildSidebar();
    void collectCollectionBooks(int generation, std::vector<KomgaSeries> series, std::size_t index);
    void rebuildSelection();
    // Saves the store and resolves the selection again; returns an error message.
    std::string saveSelection();
    // Follows the messages of an operation for the progress dialog.
    void showOutput(Runner *runner);
    // Destroys an object of m_running on the next turn.
    void retire(const void *object);
    void runSyncChain(StringList mountPoints, bool dryRun);
    void syncNextKobo(const StringList &mountPoints,
                      bool dryRun,
                      const std::shared_ptr<std::vector<int>> &codes,
                      const std::shared_ptr<StringList> &toEject);
    // Checks the Komga sync endpoint of a connected Kobo once per connection (§6).
    void checkKoboSync(const std::string &serial);
    // True when this series is hidden right now.
    bool hidesSeries(const std::string &seriesId) const;
    void updateAdultSeries();
    // Komga's libraries and series, then the shelves', into the browsing lists.
    void mergeShelves();
    // Series of each read list's books, read only while parental control is on, to hide read
    // lists whose books are all adult (SPEC-PARENTAL.md §4).
    void loadReadListSeries();
    void rebuildShelves();
    void scanNextShelf();
    void rebuildKeptBooks();
    void onParentalChanged();

private:
    std::string libraryName(const std::string &libraryId) const;

    Settings *m_settings;
    ApiKeyStore *m_apiKeyStore;
    HttpClient *m_httpClient;
    std::unique_ptr<KomgaClient> m_client;
    std::unique_ptr<ThumbnailCache> m_thumbnails;

    std::string m_komgaState = "connecting";
    std::string m_komgaMessage;
    std::string m_userEmail;

    RowList m_kobos;
    std::string m_currentKobo;
    std::string m_currentKoboName;
    std::string m_currentKoboMount;

    RowList m_libraries;
    std::string m_libraryFilter;
    std::string m_seriesSearch;
    bool m_libraryLoading = false;
    std::vector<KomgaLibrary> m_libraryList;
    std::vector<KomgaSeries> m_allSeries;
    std::vector<KomgaCollection> m_allCollections;
    std::vector<KomgaReadList> m_allReadLists;
    RowList m_series;
    RowList m_collections;
    RowList m_readLists;

    RowList m_sidebar;
    StringList m_collapsedSections;

    RowList m_books;
    std::string m_currentKind;
    std::string m_currentId;
    KomgaSeries m_currentSeries;
    KomgaCollection m_currentCollection;
    KomgaReadList m_currentReadList;
    std::vector<KomgaBook> m_seriesBooks;
    int m_openGeneration = 0;
    bool m_booksLoading = false;

    std::unique_ptr<SelectionStore> m_store;
    ResolvedSelection m_resolved;
    // Series of the direct books, from their metadata.
    std::map<std::string, KomgaBook> m_directBooks;
    std::string m_selectionError;
    int m_selectionGeneration = 0;
    // Kobo the resolved groups belong to; they stay shown while a reload resolves again.
    std::string m_resolvedKobo;
    // True from a reload until its books are known: unknown books may be adult ones.
    bool m_selectionPending = false;
    RowList m_selectionGroups;
    RowList m_selectionBooks;

    void resetProgress();
    bool m_busy = false;
    std::string m_operationTitle;
    int m_operationNumber = 0;
    bool m_lastDryRun = false;
    int m_lastSeriesPending = 0;
    std::string m_currentStep;
    std::string m_currentPhase;
    std::string m_currentBook;
    int m_progressDone = 0;
    int m_progressTotal = 0;
    RowList m_log;
    StringList m_failures;
    int m_lastExitCode = 0;
    bool m_lastSyncWrote = false;
    std::unique_ptr<VolumeBackend> m_volumes;
    std::unique_ptr<KoboMounter> m_mounter;
    std::unique_ptr<KoboBooksController> m_koboBooks;
    std::unique_ptr<ShelfEditController> m_shelfEditor;
    int m_coverStamp = 0;
    // Tests: where the Kobold Library goes instead of the documents folder.
    std::string m_koboldLibraryParent;

public:
    // After an edit of shelf metadata: covers, sidebar and content shown again.
    void shelvesEdited(const StringList &bookIds, const StringList &seriesIds);
    void setKoboldLibraryParent(const std::string &parent)
    {
        m_koboldLibraryParent = parent;
    }

private:
    // Polls the Kobos and reloads them when one appears, changes or goes.
    static constexpr std::chrono::seconds KobosRefresh{3};
    Timer m_kobosTimer;
    Timer m_patience;
    std::string m_kobosSignature;
    std::string kobosSignature() const;
    static std::string kobosSignature(const std::vector<ConnectedKobo> &connected, const std::vector<UnmountedKobo> &unmounted);
    void ejectMountPoint(const std::string &mountPoint);
    std::vector<UnmountedKobo> m_unmounted;
    std::map<std::string, std::set<std::string>> m_readListSeries;
    bool m_readListSeriesLoaded = false;
    std::vector<KomgaLibrary> m_komgaLibraries;
    std::vector<KomgaSeries> m_komgaSeries;
    std::unique_ptr<ShelfDatabase> m_shelfDatabase;
    std::shared_ptr<ShelfLibrary> m_shelfLibrary;
    RowList m_shelves;
    std::vector<std::int64_t> m_shelvesToScan;
    std::shared_ptr<ShelfScanner> m_shelfScanner;
    std::string m_shelfScanStatus;
    std::shared_ptr<SyncRunner> m_activeSync;
    std::vector<RemovalQuestion> m_removalQuestions;
    RowList m_keptBooks;
    RowList m_localFiles;
    std::unique_ptr<ApiKeyStore> m_pinStore;
    std::unique_ptr<ParentalLock> m_parental;
    std::set<std::string> m_adultSeries;
    int m_hiddenSelectionCount = 0;
    StringList m_komgaGenres;
    std::map<std::string, KoboSyncStatus> m_koboSyncStatus;
    // "<serial>@<mount point>" of the connections already checked.
    std::set<std::string> m_koboSyncChecked;
    // Connections (serial@mount point) whose series were already set (SPEC-KOBO-BOOKS.md §3.2).
    std::set<std::string> m_seriesChecked;
    void setSeriesOnConnect(const std::string &serial, const std::string &name, const std::string &mountPoint);
    std::shared_ptr<KoboSyncRunner> m_koboSyncRunner;
    std::string m_koboSyncResult;
    bool m_koboSyncResultOk = true;

    RowList m_diagnostics;
    bool m_diagnosticsRunning = false;
    std::string m_iconsFolder;
    // Operations and clients that destroy themselves at their end.
    std::set<std::shared_ptr<void>> m_running;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
