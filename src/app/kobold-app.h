/* SPDX-License-Identifier: MIT */

/* What the interface knows of Kobold: a C interface over the controllers, which run on a thread of their own.
 *
 * Every function here is called from the thread that made the KoboldApp, and every callback and signal comes back in
 * its main context, in the order things happened. Actions return at once and are done later. What is shown is read
 * from lists that never change: a new one replaces the former, and the "changed" signal tells so.
 */

#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

/* The texts of the program, in the user's language. Call it first. */
void kobold_translations_setup (void);
/* The program's version. */
const char *kobold_version (void);
/* The folder of the pictures the user can choose for the program: the one of the sources for a program that was not
 * installed. */
char *kobold_icons_folder (void) G_GNUC_WARN_UNUSED_RESULT;
/* A text with %1, %2, … replaced by the arguments, which end with NULL. */
char *kobold_format (const char *text, ...) G_GNUC_NULL_TERMINATED G_GNUC_WARN_UNUSED_RESULT;

/* One row: texts, numbers and booleans by name. Reading a name the row does not have is a programming error. */
typedef struct _KoboldItem KoboldItem;

KoboldItem *kobold_item_ref (const KoboldItem *item);
void kobold_item_unref (KoboldItem *item);
/* Valid as long as the item is. */
const char *kobold_item_text (const KoboldItem *item, const char *name);
gint64 kobold_item_number (const KoboldItem *item, const char *name);
gboolean kobold_item_flag (const KoboldItem *item, const char *name);

G_DEFINE_AUTOPTR_CLEANUP_FUNC (KoboldItem, kobold_item_unref)

/* Rows that never change. A row that is the same in the next list is the same item. */
typedef struct _KoboldList KoboldList;

KoboldList *kobold_list_ref (KoboldList *list);
void kobold_list_unref (KoboldList *list);
guint kobold_list_size (const KoboldList *list);
/* Valid as long as the list or a reference to the item is. */
const KoboldItem *kobold_list_get (const KoboldList *list, guint position);

G_DEFINE_AUTOPTR_CLEANUP_FUNC (KoboldList, kobold_list_unref)

/* What can be read. The topics of the first group have a single row, always there. */
typedef enum
{
  /* state ("connecting", "ready", "noKey", "error"), message, url, email, hasShelves */
  KOBOLD_TOPIC_KOMGA,
  /* serial, name, connected, mountable, unknownUnmounted, syncInstalled, syncMessage, syncFix, syncBusy, syncResult,
   * syncResultOk */
  KOBOLD_TOPIC_KOBO,
  /* loading */
  KOBOLD_TOPIC_LIBRARY,
  /* kind, id, title, details, cover, followed, volumes, loading, onShelf */
  KOBOLD_TOPIC_CONTENT,
  /* count, hidden, error */
  KOBOLD_TOPIC_SELECTION,
  /* busy, title, step, done, total, dryRun, exitCode, wrote, seriesPending, failures (lines), failureCount,
   * number (of operations started so far: one can start and end between two changes) */
  KOBOLD_TOPIC_OPERATION,
  /* ejectAfterSync, seriesOnConnect, showSeriesSteps, appIcon, libraryParent */
  KOBOLD_TOPIC_SETTINGS,
  /* stamp (changes with the covers), cacheSize (see kobold_app_measure_covers) */
  KOBOLD_TOPIC_COVERS,
  /* enabled, locked, ageLimit, keywords, autoLockMinutes */
  KOBOLD_TOPIC_PARENTAL,
  /* scanning, status */
  KOBOLD_TOPIC_SHELF_SCAN,
  /* running */
  KOBOLD_TOPIC_CHECKS,
  /* serial, name, busy, error, message, total, hidden, adult, checked, and what each action would change: hide, show,
   * markRead, markUnread, delete */
  KOBOLD_TOPIC_KOBO_BOOKS,
  /* kind ("", "book", "books", "series"), title, id, coverChoice, coverPage, pageCount, cover, busy, error, message,
   * lookupText, hasComicVineKey */
  KOBOLD_TOPIC_EDITOR,

  /* serial, name, model, connected, profile, profileSource, koboSync, koboSyncMessage, sideloaded, backupBeforeSync */
  KOBOLD_TOPIC_KOBOS,
  /* kind ("header", "series", "collection", "readlist"), id, title, subtitle, badge, followed, expanded, current */
  KOBOLD_TOPIC_SIDEBAR,
  /* id, title, subtitle, selection ("none", "group", "direct"), groupName, skipReason */
  KOBOLD_TOPIC_BOOKS,
  /* kind, kindLabel, id, name, volumes, count (-1 when unknown) */
  KOBOLD_TOPIC_SELECTION_GROUPS,
  /* id, title, format */
  KOBOLD_TOPIC_SELECTION_BOOKS,
  /* path, name, missing */
  KOBOLD_TOPIC_LOCAL_FILES,
  /* bookId, label, reason */
  KOBOLD_TOPIC_KEPT_BOOKS,
  /* kind, message */
  KOBOLD_TOPIC_LOG,
  /* bookId, kind (1 deselected, 2 file deselected, 3 gone from its library, 4 file gone from the computer), label, size */
  KOBOLD_TOPIC_REMOVAL_QUESTIONS,
  /* level (0 good, 1 warning, 2 error), message, hint */
  KOBOLD_TOPIC_DIAGNOSTICS,
  /* id, name, path, books, lastScan, available */
  KOBOLD_TOPIC_SHELVES,
  /* name, adult */
  KOBOLD_TOPIC_GENRES,
  /* name */
  KOBOLD_TOPIC_COMIC_PROFILES,
  /* contentId, title, details, originLabel, hidden, marked, thumbnail */
  KOBOLD_TOPIC_KOBO_BOOK_LIST,
  /* batch, date, lines, undone, isUndo */
  KOBOLD_TOPIC_KOBO_HISTORY,
  /* path, date */
  KOBOLD_TOPIC_KOBO_BACKUPS,
  /* field, label, value, sourceLabel, manual, mixed, multiline */
  KOBOLD_TOPIC_EDITOR_FIELDS,
  /* label, coverUrl */
  KOBOLD_TOPIC_LOOKUP_RESULTS,
  /* field, label, current, found, checked */
  KOBOLD_TOPIC_LOOKUP_COMPARISON,
  KOBOLD_N_TOPICS
} KoboldTopic;

/* The detail of the "changed" signal for a topic: "changed::komga", "changed::kobo-books", … */
const char *kobold_topic_name (KoboldTopic topic);

/* What happened once, with a message to show. */
typedef enum
{
  /* A Kobo was mounted or ejected, or could not be. */
  KOBOLD_EVENT_MOUNT,
  /* The series of a Kobo that was just connected were set. */
  KOBOLD_EVENT_SERIES_SET,
  /* The parental PIN was accepted or refused. */
  KOBOLD_EVENT_PARENTAL,
  /* The Komga key was checked. */
  KOBOLD_EVENT_API_KEY,
  /* Komga needs the user's email and password: answer with kobold_app_provide_credentials(). */
  KOBOLD_EVENT_CREDENTIALS_NEEDED,
  /* A sync waits for answers: see KOBOLD_TOPIC_REMOVAL_QUESTIONS. */
  KOBOLD_EVENT_REMOVALS,
  /* The values of an online lookup were applied, or could not be. */
  KOBOLD_EVENT_LOOKUP,
} KoboldEvent;

/* Signals:
 *   "changed" (guint topic), with the topic's name as detail
 *   "event" (guint event, gboolean ok, const char *message) */
#define KOBOLD_TYPE_APP (kobold_app_get_type ())
G_DECLARE_FINAL_TYPE (KoboldApp, kobold_app, KOBOLD, APP, GObject)

/* icons: see kobold_icons_folder(). Reads the settings, without the network or the
 * keyring. The last reference waits for what is being written, and gives the rest up. */
KoboldApp *kobold_app_new (const char *icons);
/* Reads the key from the keyring and connects to Komga. */
void kobold_app_start (KoboldApp *self);
/* The current rows of a topic; the caller owns the reference. */
KoboldList *kobold_app_get (KoboldApp *self, KoboldTopic topic) G_GNUC_WARN_UNUSED_RESULT;
/* The row of a topic that has a single one; valid until the topic changes. */
const KoboldItem *kobold_app_get_state (KoboldApp *self, KoboldTopic topic);

/* The end of an action: error is NULL when it is done. Not called once the owner is gone. */
typedef void (*KoboldReply) (gpointer owner, const char *error);
/* A cover, three bytes (red, green, blue) for each pixel; pixels is NULL when there is none. Not called once the owner is
 * gone or the request cancelled. */
typedef void (*KoboldCoverReply) (gpointer owner, GBytes *pixels, int width, int height);

/* address: "series/<id>", "book/<id>", "file:<path>", or an http(s) address. The cover is at most that high. */
void kobold_app_load_cover (KoboldApp *self, const char *address, int height, GCancellable *cancellable, gpointer owner, KoboldCoverReply reply);

/* The Kobos. */
void kobold_app_set_current_kobo (KoboldApp *self, const char *serial);
void kobold_app_reload_kobos (KoboldApp *self);
/* An empty serial mounts the first Kobo never seen before. */
void kobold_app_mount_kobo (KoboldApp *self, const char *serial);
void kobold_app_eject_kobo (KoboldApp *self, const char *serial);
void kobold_app_rename_kobo (KoboldApp *self, const char *serial, const char *name, gpointer owner, KoboldReply reply);
/* An empty profile goes back to the one of the model. */
void kobold_app_set_comic_profile (KoboldApp *self, const char *serial, const char *profile);
void kobold_app_set_backup_before_sync (KoboldApp *self, const char *serial, gboolean backup);
/* action: "install", "reinstall", "uninstall", "changeKey", "reset", "sideloadOn" or "sideloadOff". */
void kobold_app_run_kobo_sync (KoboldApp *self, const char *serial, const char *action);
/* The password is used once and not kept. */
void kobold_app_provide_credentials (KoboldApp *self, const char *email, const char *password);
void kobold_app_cancel_credentials (KoboldApp *self);

/* The library. */
void kobold_app_reload_library (KoboldApp *self);
void kobold_app_search (KoboldApp *self, const char *text);
void kobold_app_toggle_section (KoboldApp *self, const char *id);
void kobold_app_open_item (KoboldApp *self, const char *kind, const char *id);

/* The selection of the current Kobo. */
/* What is wrong with a volume range such as 1-3,7; NULL when it is right or empty. */
char *kobold_check_volumes (const char *volumes) G_GNUC_WARN_UNUSED_RESULT;
void kobold_app_follow_current (KoboldApp *self, gboolean followed, const char *volumes, gpointer owner, KoboldReply reply);
void kobold_app_follow_series (KoboldApp *self, const char *id, gboolean followed, gpointer owner, KoboldReply reply);
void kobold_app_select_book (KoboldApp *self, const char *id, gboolean selected, gpointer owner, KoboldReply reply);
/* kind: "series", "collection", "readlist" or "book". */
void kobold_app_remove_selected (KoboldApp *self, const char *kind, const char *id, gpointer owner, KoboldReply reply);
void kobold_app_add_local_files (KoboldApp *self, const char *const *paths, gpointer owner, KoboldReply reply);
void kobold_app_remove_local_file (KoboldApp *self, const char *path, gpointer owner, KoboldReply reply);
void kobold_app_remove_kept_book (KoboldApp *self, const char *id, gpointer owner, KoboldReply reply);

/* Operations: one at a time. */
void kobold_app_sync (KoboldApp *self, gboolean dry_run);
void kobold_app_sync_all (KoboldApp *self, gboolean dry_run);
void kobold_app_send_progress (KoboldApp *self, gboolean dry_run);
/* Answers KOBOLD_EVENT_REMOVALS: the books to remove; the others asked about are kept. */
void kobold_app_answer_removals (KoboldApp *self, const char *const *removed);
void kobold_app_cancel_removals (KoboldApp *self);

/* Settings. */
void kobold_app_set_komga_url (KoboldApp *self, const char *url, gpointer owner, KoboldReply reply);
/* Answers with KOBOLD_EVENT_API_KEY. */
void kobold_app_save_api_key (KoboldApp *self, const char *key);
void kobold_app_set_eject_after_sync (KoboldApp *self, gboolean eject);
void kobold_app_set_series_on_connect (KoboldApp *self, gboolean on);
void kobold_app_set_show_series_steps (KoboldApp *self, gboolean show);
void kobold_app_clear_cover_cache (KoboldApp *self);
/* Reads the size of the covers on the disk again. */
void kobold_app_measure_covers (KoboldApp *self);
/* icon: "peek", "sync" or "face". */
void kobold_app_set_icon (KoboldApp *self, const char *icon);
void kobold_app_run_checks (KoboldApp *self);

/* Parental control. The first three answer with KOBOLD_EVENT_PARENTAL. */
void kobold_app_unlock_parental (KoboldApp *self, const char *pin);
void kobold_app_enable_parental (KoboldApp *self, const char *pin);
void kobold_app_disable_parental (KoboldApp *self, const char *pin);
void kobold_app_lock_parental (KoboldApp *self);
/* The user did something: puts off the lock for inactivity. */
void kobold_app_touch (KoboldApp *self);
/* keywords: separated by commas. */
void kobold_app_set_parental_rules (KoboldApp *self, int age_limit, const char *keywords, gpointer owner, KoboldReply reply);
void kobold_app_set_auto_lock (KoboldApp *self, int minutes);
void kobold_app_load_genres (KoboldApp *self);

/* Shelves. */
void kobold_app_add_shelf (KoboldApp *self, const char *name, const char *path, gpointer owner, KoboldReply reply);
void kobold_app_create_library (KoboldApp *self, gpointer owner, KoboldReply reply);
void kobold_app_rename_shelf (KoboldApp *self, gint64 id, const char *name, gpointer owner, KoboldReply reply);
void kobold_app_remove_shelf (KoboldApp *self, gint64 id);
void kobold_app_scan_shelf (KoboldApp *self, gint64 id);
void kobold_app_export_edits (KoboldApp *self, const char *path, gpointer owner, KoboldReply reply);
/* What was imported is in the message of KOBOLD_TOPIC_EDITOR. */
void kobold_app_import_edits (KoboldApp *self, const char *path, gpointer owner, KoboldReply reply);
void kobold_app_load_comicvine_key (KoboldApp *self);
/* An empty key removes the one in the keyring. */
void kobold_app_save_comicvine_key (KoboldApp *self, const char *key);

/* The editor of what is on a shelf, and its online lookup. */
void kobold_app_edit_book (KoboldApp *self, const char *id, gpointer owner, KoboldReply reply);
void kobold_app_edit_series (KoboldApp *self, const char *id, gpointer owner, KoboldReply reply);
/* Edits together every book of the series being edited. */
void kobold_app_edit_volumes (KoboldApp *self, gpointer owner, KoboldReply reply);
/* The text of each field, in the same order. */
void kobold_app_save_fields (KoboldApp *self, const char *const *fields, const char *const *values, gpointer owner, KoboldReply reply);
void kobold_app_clear_field (KoboldApp *self, const char *field, gpointer owner, KoboldReply reply);
/* The first page is 0. */
void kobold_app_set_cover_page (KoboldApp *self, int page, gpointer owner, KoboldReply reply);
void kobold_app_set_cover_image (KoboldApp *self, const char *path, gpointer owner, KoboldReply reply);
void kobold_app_reset_cover (KoboldApp *self, gpointer owner, KoboldReply reply);
void kobold_app_lookup (KoboldApp *self, const char *text);
void kobold_app_choose_result (KoboldApp *self, guint position);
void kobold_app_check_field (KoboldApp *self, const char *field, gboolean checked);
/* to_volumes: the genres and age of a series also go to its books. */
void kobold_app_apply_lookup (KoboldApp *self, gboolean to_volumes);

/* The books of a Kobo. */
void kobold_app_open_kobo_books (KoboldApp *self, const char *serial);
void kobold_app_reload_kobo_books (KoboldApp *self);
/* origin: "", "store", "komga", "kobold" or "other"; visibility: "", "shown" or "hidden". */
void kobold_app_filter_kobo_books (KoboldApp *self, const char *text, const char *origin, const char *visibility);
void kobold_app_check_kobo_book (KoboldApp *self, const char *id, gboolean checked);
/* Every book the filters show. */
void kobold_app_check_kobo_books (KoboldApp *self, gboolean checked);
/* action: "hide", "show", "markRead", "markUnread" or "delete". */
void kobold_app_change_kobo_books (KoboldApp *self, const char *action);
void kobold_app_undo_kobo_change (KoboldApp *self, const char *batch);
void kobold_app_restore_kobo_backup (KoboldApp *self, const char *path);

G_END_DECLS
