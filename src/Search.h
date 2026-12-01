#pragma once

#include "Database.h"

#include <QList>
#include <QString>

#include <functional>

// Recherche façon KeePassXC.
//
//   banque              tous les champs (mot de passe compris)
//   mdp:1234            un champ précis (voir fieldHelp())
//   "carte bleue"       expression exacte (guillemets)
//   -netflix            exclusion
//   banque url:fr       plusieurs termes : tous doivent correspondre
//
// La comparaison ignore la casse et les accents (é = e).
class SearchQuery
{
public:
    explicit SearchQuery(const QString& text);

    bool isEmpty() const { return m_terms.isEmpty(); }
    bool matches(const PasswordEntry& entry, const QString& groupName) const;
    bool matches(const JellyfinUser& user) const;

    // Texte d'aide (HTML) affiché par le bouton « ? ».
    static QString helpHtml();

private:
    enum class Field { Any, Title, Username, Password, Url, Notes, Attachment, Group, RealName, Email };

    struct Term
    {
        Field field = Field::Any;
        QString text; // déjà normalisé
        bool exclude = false;
    };

    static QString normalize(const QString& s);
    static bool contains(const QString& haystack, const QString& normalizedNeedle);
    bool evaluate(const std::function<bool(Field, const QString&)>& test) const;

    QList<Term> m_terms;
};
