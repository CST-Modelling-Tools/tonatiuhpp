#pragma once

#include <QString>

class BenchmarkRunner
{
public:
    QString sceneFileName(const QString& configFileName, QString* errorMessage) const;
    int run(const QString& configFileName, QString* errorMessage) const;
};
