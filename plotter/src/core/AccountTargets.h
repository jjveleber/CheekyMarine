#pragma once
#include "plotter/AccountSecrets.h"
#include <QString>

// One wa-creel Firebase project the plotter can sign in to. Project ids, buckets and API keys come from
// wa-creel static/js/firebase-config.js. appId, tvClientId, functionUrl and projectNumber are empty until
// the owner's console steps are done for that project (staging and prod done 2026-12-12). tvClientSecret is never in git (the repo is public): it comes from the
// build, see CM_TV_SECRET_* in plotter/CMakeLists.txt. With an empty tvClientId or tvClientSecret sign-in is
// not offered.
// projectNumber is unused for now.
struct AccountTarget {
    QString projectId, projectNumber, apiKey, bucket, appId, tvClientId, tvClientSecret, functionUrl;
};

// "wa-creel" and "wa-creel-staging"; nullptr for anything else.
inline const AccountTarget* accountTarget(const QString& project)
{
    static const AccountTarget prod{QStringLiteral("wa-creel"), QStringLiteral("969186987830"), QStringLiteral("AIzaSyATNE_4zv2Xo1VEokOUWA2MKgn4GxkHYzY"),
        QStringLiteral("wa-creel.firebasestorage.app"), QStringLiteral("1:969186987830:web:e184dd85ba83d742766d97"),
        QStringLiteral("969186987830-k5df96qpfcaa34hlnd1k7f1ki7vone2b.apps.googleusercontent.com"), QStringLiteral(CM_TV_SECRET_PROD),
        QStringLiteral("https://us-west1-wa-creel.cloudfunctions.net/plotter_app_check")};
    static const AccountTarget staging{QStringLiteral("wa-creel-staging"), QStringLiteral("682674553595"), QStringLiteral("AIzaSyCIKDXVfIXeELttMKs6CbbQvAO2HqGijq8"),
        QStringLiteral("wa-creel-staging.firebasestorage.app"), QStringLiteral("1:682674553595:web:e8a3076ce4c1d810ca665e"),
        QStringLiteral("682674553595-3rtbq067706fdq6bq8roq0e4eompqv00.apps.googleusercontent.com"), QStringLiteral(CM_TV_SECRET_STAGING),
        QStringLiteral("https://us-west1-wa-creel-staging.cloudfunctions.net/plotter_app_check")};
    if (project == prod.projectId)
        return &prod;
    if (project == staging.projectId)
        return &staging;
    return nullptr;
}
