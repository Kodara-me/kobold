// SPDX-License-Identifier: MIT

#include "translations.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>

#ifdef KOBOLD_COMPAT_I18N
namespace
{
// The gettext catalog embedded in the application (po/<language>/kobold.po), for builds
// without KDE's ki18n: msgctxt, plurals and multi-line strings are read; fuzzy entries are not
// used.
class PoCatalog : public KoboldCompat::Catalog
{
public:
    bool load(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return false;
        }
        parse(QString::fromUtf8(file.readAll()));
        return !m_entries.isEmpty();
    }

    bool lookup(const char *context, const char *text, qlonglong count, QString *result) const override
    {
        const auto it = m_entries.constFind(key(context, text));
        if (it == m_entries.constEnd() || it->forms.isEmpty()) {
            return false;
        }
        const int index = count < 0 ? 0 : qBound(0, pluralIndex(count), int(it->forms.size()) - 1);
        const QString form = it->forms.at(index);
        if (form.isEmpty()) {
            return false;
        }
        *result = form;
        return true;
    }

private:
    struct Entry {
        QStringList forms;
    };

    static QString key(const char *context, const char *text)
    {
        return (context ? QString::fromUtf8(context) : QString()) + QLatin1Char('\x04') + QString::fromUtf8(text);
    }

    int pluralIndex(qlonglong n) const
    {
        // The two forms in use: French "n > 1", and the usual "n != 1".
        return m_pluralGreaterThanOne ? (n > 1 ? 1 : 0) : (n != 1 ? 1 : 0);
    }

    static QString unquote(const QString &line)
    {
        const int start = line.indexOf(QLatin1Char('"'));
        const int end = line.lastIndexOf(QLatin1Char('"'));
        if (start < 0 || end <= start) {
            return {};
        }
        QString out;
        const QString raw = line.mid(start + 1, end - start - 1);
        for (qsizetype i = 0; i < raw.size(); ++i) {
            if (raw.at(i) != QLatin1Char('\\') || i + 1 >= raw.size()) {
                out += raw.at(i);
                continue;
            }
            const QChar next = raw.at(++i);
            switch (next.unicode()) {
            case 'n':
                out += QLatin1Char('\n');
                break;
            case 't':
                out += QLatin1Char('\t');
                break;
            default:
                out += next;
            }
        }
        return out;
    }

    void flush(QString &context, QString &id, QStringList &forms, bool fuzzy)
    {
        if (id.isEmpty()) {
            // The header: the plural rule.
            if (!forms.isEmpty()) {
                m_pluralGreaterThanOne = forms.first().contains(QLatin1String("plural=(n > 1)")) || forms.first().contains(QLatin1String("plural=n > 1"));
            }
        } else if (!fuzzy && !forms.isEmpty()) {
            m_entries.insert(key(context.isNull() ? nullptr : context.toUtf8().constData(), id.toUtf8().constData()), Entry{forms});
        }
        context = QString();
        id = QString();
        forms.clear();
    }

    void parse(const QString &content)
    {
        QString context;
        QString id;
        QStringList forms;
        bool fuzzy = false;
        bool inContext = false;
        bool inId = false;
        int formIndex = -1;
        for (const QString &rawLine : content.split(QLatin1Char('\n'))) {
            const QString line = rawLine.trimmed();
            if (line.startsWith(QLatin1String("#,"))) {
                fuzzy = fuzzy || line.contains(QLatin1String("fuzzy"));
                continue;
            }
            if (line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            if (line.isEmpty()) {
                flush(context, id, forms, fuzzy);
                fuzzy = false;
                inContext = inId = false;
                formIndex = -1;
                continue;
            }
            if (line.startsWith(QLatin1String("msgctxt"))) {
                // A new entry begins here when the previous one was not closed by a blank line.
                if (!id.isNull() || !forms.isEmpty()) {
                    flush(context, id, forms, fuzzy);
                }
                context = unquote(line);
                inContext = true;
                inId = false;
                formIndex = -1;
            } else if (line.startsWith(QLatin1String("msgid_plural"))) {
                inContext = inId = false;
                formIndex = -1;
            } else if (line.startsWith(QLatin1String("msgid"))) {
                if (!id.isNull() || !forms.isEmpty()) {
                    flush(context, id, forms, fuzzy);
                }
                id = unquote(line);
                inContext = false;
                inId = true;
                formIndex = -1;
            } else if (line.startsWith(QLatin1String("msgstr"))) {
                inContext = inId = false;
                if (line.startsWith(QLatin1String("msgstr["))) {
                    formIndex = line.mid(7, line.indexOf(QLatin1Char(']')) - 7).toInt();
                } else {
                    formIndex = 0;
                }
                while (forms.size() <= formIndex) {
                    forms.append(QString());
                }
                forms[formIndex] = unquote(line);
            } else if (line.startsWith(QLatin1Char('"'))) {
                if (formIndex >= 0) {
                    forms[formIndex] += unquote(line);
                } else if (inId) {
                    id += unquote(line);
                } else if (inContext) {
                    context += unquote(line);
                }
            }
        }
        flush(context, id, forms, fuzzy);
    }

    QHash<QString, Entry> m_entries;
    bool m_pluralGreaterThanOne = false;
};
}
#endif

void useBuildTreeTranslations()
{
#ifdef KOBOLD_COMPAT_I18N
    // The catalog of the user's language, from the system's preferred languages ("fr-CA" uses
    // "fr"); English is the source text.
    static PoCatalog catalog;
    for (const QString &name : QLocale::system().uiLanguages()) {
        const QString language = name.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower();
        if (language == QLatin1String("en")) {
            return;
        }
        if (catalog.load(QStringLiteral(":/kobold/po/%1/kobold.po").arg(language))) {
            KoboldCompat::catalog() = &catalog;
            return;
        }
    }
#else
    const QString buildBin = QFileInfo(QStringLiteral(KOBOLD_BUILD_DIR "/bin")).canonicalFilePath();
    if (buildBin.isEmpty() || QFileInfo(QCoreApplication::applicationDirPath()).canonicalFilePath() != buildBin) {
        return;
    }
    KLocalizedString::addDomainLocaleDir("kobold", QStringLiteral(KOBOLD_BUILD_DIR "/locale"));
#endif
}
