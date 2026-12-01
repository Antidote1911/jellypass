#include "Search.h"

#include <QCoreApplication>
#include <QHash>

#include <functional>

namespace {

QString tr(const char* s)
{
    return QCoreApplication::translate("SearchQuery", s);
}

} // namespace

SearchQuery::SearchQuery(const QString& text)
{
    // Préfixes reconnus (français et anglais, comme KeePassXC).
    static const QHash<QString, Field> prefixes = {
        {"titre", Field::Title},      {"t", Field::Title},         {"title", Field::Title},
        {"identifiant", Field::Username}, {"id", Field::Username}, {"u", Field::Username},
        {"user", Field::Username},    {"pseudo", Field::Username}, {"mdp", Field::Password},
        {"p", Field::Password},       {"pw", Field::Password},     {"pass", Field::Password},
        {"password", Field::Password}, {"url", Field::Url},        {"notes", Field::Notes},
        {"n", Field::Notes},          {"pj", Field::Attachment},   {"fichier", Field::Attachment},
        {"attach", Field::Attachment}, {"groupe", Field::Group},   {"g", Field::Group},
        {"group", Field::Group},      {"nom", Field::RealName},    {"name", Field::RealName},
        {"email", Field::Email},      {"mail", Field::Email},      {"e", Field::Email},
    };

    // Découpage en mots, en respectant les guillemets : mdp:"a b" ou "carte bleue".
    QStringList tokens;
    QString current;
    bool quoted = false;
    for (const QChar ch : text) {
        if (ch == QLatin1Char('"')) {
            quoted = !quoted;
        } else if (ch.isSpace() && !quoted) {
            if (!current.isEmpty())
                tokens << current;
            current.clear();
        } else {
            current += ch;
        }
    }
    if (!current.isEmpty())
        tokens << current;

    for (QString token : tokens) {
        Term term;
        if (token.size() > 1 && token.startsWith(QLatin1Char('-'))) {
            term.exclude = true;
            token.remove(0, 1);
        }
        const int colon = token.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            const auto it = prefixes.constFind(token.left(colon).toLower());
            if (it != prefixes.cend()) {
                term.field = *it;
                token = token.mid(colon + 1);
            }
        }
        term.text = normalize(token);
        if (!term.text.isEmpty())
            m_terms << term;
    }
}

QString SearchQuery::normalize(const QString& s)
{
    // Minuscules + suppression des accents (décomposition NFD puis retrait des diacritiques).
    const QString decomposed = s.normalized(QString::NormalizationForm_D).toCaseFolded();
    QString out;
    out.reserve(decomposed.size());
    for (const QChar ch : decomposed)
        if (ch.category() != QChar::Mark_NonSpacing)
            out += ch;
    return out;
}

bool SearchQuery::contains(const QString& haystack, const QString& normalizedNeedle)
{
    return !haystack.isEmpty() && normalize(haystack).contains(normalizedNeedle);
}

bool SearchQuery::evaluate(const std::function<bool(Field, const QString&)>& test) const
{
    for (const Term& t : m_terms)
        if (test(t.field, t.text) == t.exclude)
            return false;
    return true;
}

bool SearchQuery::matches(const PasswordEntry& e, const QString& groupName) const
{
    return evaluate([&](Field field, const QString& needle) {
        auto attachments = [&] {
            for (const auto& a : e.attachments)
                if (contains(a.name, needle))
                    return true;
            return false;
        };
        switch (field) {
        case Field::Title: return contains(e.title, needle);
        case Field::Username: return contains(e.username, needle);
        case Field::Password: return contains(e.password, needle);
        case Field::Url: return contains(e.url, needle);
        case Field::Notes: return contains(e.notes, needle);
        case Field::Attachment: return attachments();
        case Field::Group: return contains(groupName, needle);
        case Field::RealName:
        case Field::Email: return false;
        case Field::Any:
            return contains(e.title, needle) || contains(e.username, needle) || contains(e.password, needle)
                || contains(e.url, needle) || contains(e.notes, needle) || contains(groupName, needle)
                || attachments();
        }
        return false;
    });
}

bool SearchQuery::matches(const JellyfinUser& u) const
{
    return evaluate([&](Field field, const QString& needle) {
        auto attachments = [&] {
            for (const auto& a : u.attachments)
                if (contains(a.name, needle))
                    return true;
            return false;
        };
        switch (field) {
        case Field::Title:
        case Field::Username: return contains(u.username, needle);
        case Field::Password: return contains(u.password, needle);
        case Field::Notes: return contains(u.notes, needle);
        case Field::RealName: return contains(u.realName, needle);
        case Field::Email: return contains(u.email, needle);
        case Field::Attachment: return attachments();
        case Field::Url:
        case Field::Group: return false;
        case Field::Any:
            return contains(u.username, needle) || contains(u.realName, needle) || contains(u.email, needle)
                || contains(u.password, needle) || contains(u.notes, needle) || attachments();
        }
        return false;
    });
}

QString SearchQuery::helpHtml()
{
    return tr("<h3>Recherche</h3>"
              "<p>Sans préfixe, la recherche porte sur <b>tous les champs, mot de passe compris</b>. "
              "Majuscules et accents sont ignorés. Plusieurs termes doivent <b>tous</b> correspondre.</p>"
              "<table cellspacing='4'>"
              "<tr><td><code>titre:</code> <code>t:</code></td><td>titre</td></tr>"
              "<tr><td><code>id:</code> <code>u:</code> <code>pseudo:</code></td><td>identifiant / pseudo</td></tr>"
              "<tr><td><code>mdp:</code> <code>p:</code></td><td>mot de passe</td></tr>"
              "<tr><td><code>url:</code></td><td>adresse</td></tr>"
              "<tr><td><code>notes:</code> <code>n:</code></td><td>notes</td></tr>"
              "<tr><td><code>groupe:</code> <code>g:</code></td><td>nom du groupe</td></tr>"
              "<tr><td><code>pj:</code> <code>fichier:</code></td><td>nom d'une pièce jointe</td></tr>"
              "<tr><td><code>nom:</code> <code>email:</code></td><td>nom réel, e-mail (Jellyfin)</td></tr>"
              "</table>"
              "<p><b>Exemples</b><br>"
              "<code>banque -pro</code> : contient « banque » mais pas « pro »<br>"
              "<code>mdp:1234</code> : mots de passe contenant 1234<br>"
              "<code>\"carte bleue\" url:.fr</code> : expression exacte + adresse en .fr</p>"
              "<p>Échap efface la recherche.</p>");
}
