#pragma once
#include <QString>

// One wa-creel Firebase project the plotter can sign in to. Project ids, buckets and API keys come from
// wa-creel static/js/firebase-config.js. appId, tvClientId, tvClientSecret, functionUrl and projectNumber
// are empty until the owner's console steps are done; with an empty tvClientId sign-in is not offered.
// projectNumber is unused for now.
struct AccountTarget {
    QString projectId, projectNumber, apiKey, bucket, appId, tvClientId, tvClientSecret, functionUrl;
};

// "wa-creel" and "wa-creel-staging"; nullptr for anything else.
inline const AccountTarget* accountTarget(const QString& project)
{
    static const AccountTarget prod{QStringLiteral("wa-creel"), {}, QStringLiteral("AIzaSyATNE_4zv2Xo1VEokOUWA2MKgn4GxkHYzY"),
        QStringLiteral("wa-creel.firebasestorage.app"), {}, {}, {}, {}};
    static const AccountTarget staging{QStringLiteral("wa-creel-staging"), {}, QStringLiteral("AIzaSyCIKDXVfIXeELttMKs6CbbQvAO2HqGijq8"),
        QStringLiteral("wa-creel-staging.firebasestorage.app"), {}, {}, {}, {}};
    if (project == prod.projectId)
        return &prod;
    if (project == staging.projectId)
        return &staging;
    return nullptr;
}
