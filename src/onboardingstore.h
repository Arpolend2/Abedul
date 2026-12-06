#pragma once

#include <QRegularExpression>
#include <QSettings>
#include <QDebug>

class OnboardingStore
{
public:
    static bool seen(const QString &page)
    {
        if (!valid(page))
            return false;
        QSettings settings;
        const bool result = settings.value(QStringLiteral("onboarding/") + page, false).toBool();
        if (settings.status() != QSettings::NoError)
            qWarning() << "Could not read onboarding state for" << page;
        return result;
    }

    static bool finish(const QString &page)
    {
        if (!valid(page))
            return false;
        return save(QStringLiteral("onboarding/") + page);
    }

    static bool disabled()
    {
        QSettings settings;
        const bool result = settings.value(QStringLiteral("onboardingDisabled"), false).toBool();
        if (settings.status() != QSettings::NoError)
            qWarning() << "Could not read the onboarding preference";
        return result;
    }

    static bool disable()
    {
        return save(QStringLiteral("onboardingDisabled"));
    }

private:
    static bool save(const QString &key)
    {
        QSettings settings;
        const bool hadValue = settings.contains(key);
        const QVariant previousValue = settings.value(key);
        settings.setValue(key, true);
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            if (hadValue)
                settings.setValue(key, previousValue);
            else
                settings.remove(key);
            settings.sync();
            qWarning() << "Could not save onboarding state for" << key;
            return false;
        }
        return true;
    }

    static bool valid(const QString &page)
    {
        static const QRegularExpression pattern(QStringLiteral("^[a-z][a-z0-9-]*$"));
        if (pattern.match(page).hasMatch())
            return true;
        qWarning() << "Invalid onboarding page key:" << page;
        return false;
    }
};
