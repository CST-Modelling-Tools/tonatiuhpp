#pragma once
#include "core/PhaseTiming.h"

#include <cmath>
#include <limits>
#include <QLocale>

#include "libraries/TonatiuhLibraries.h"
#include <QFile>
#include <QFileDevice>
#include <QSaveFile>
#include <QString>
#include <QTextStream>

#include "libraries/math/2D/Box2D.h"
#include "libraries/math/2D/Matrix2D.h"

// Widget-free serialization of the completed numerical flux grid.
// No optical calculation or normalization belongs in this writer.
// Keep the legacy TSV layout, row order and UV-coordinate header.
namespace FluxAnalysisTsvWriter
{
inline bool fail(QString* error, const QString& message)
{
    if (error)
        *error = message;
    return false;
}

inline bool write(const QString& fileName, const Matrix2D<double>& bins,
                  const Box2D& box, bool withCoords,
                  QString* error = nullptr)
{
    TONATIUHPP_PHASE_SCOPE(phaseTiming, "flux_tsv_write");
    if (error)
        error->clear();
    if (fileName.trimmed().isEmpty())
        return fail(error, "Flux analysis output path is empty.");
    if (bins.rows() <= 0 || bins.cols() <= 0 || bins.isEmpty() || !box.isValid()
        || !std::isfinite(box.size().x) || !std::isfinite(box.size().y)
        || box.size().x <= 0. || box.size().y <= 0.)
        return fail(error, "Flux analysis output has invalid cells or bounds.");
    for (double flux : bins.data())
        if (!std::isfinite(flux) || flux < 0.)
            return fail(error, "Flux analysis output has invalid cells: non-finite or negative flux.");

    const double uStep = box.size().x / bins.rows();
    const double vStep = box.size().y / bins.cols();
    if (!std::isfinite(uStep) || !std::isfinite(vStep))
        return fail(error, "Flux analysis output has invalid cell coordinates.");

    // QSaveFile writes beside the destination then commits on success.
    // Legacy seven-argument callers may replace a previous TSV; write/flush
    // failures do not destroy an existing scientifically accepted output.
    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly))
        return fail(error, QString("Cannot open flux output '%1': %2")
                          .arg(fileName, file.errorString()));

    QTextStream out(&file);
    out.setLocale(QLocale::c());
    out.setRealNumberNotation(QTextStream::SmartNotation);
    out.setRealNumberPrecision(std::numeric_limits<double>::max_digits10);
    if (withCoords) {
        out << "x(m)\ty(m)\tFlux(W/m2)\n";
        for (int r = 0; r < bins.rows(); ++r) {
            for (int c = 0; c < bins.cols(); ++c)
                out << box.min().x + uStep * (r + 0.5) << "\t"
                    << box.min().y + vStep * (c + 0.5) << "\t"
                    << bins(r, c) << "\n";
        }
    } else {
        for (int r = 0; r < bins.rows(); ++r) {
            for (int c = 0; c < bins.cols(); ++c)
                out << bins(r, c) << "\t";
            out << "\n";
        }
    }

    out.flush();
    const bool streamOk = out.status() == QTextStream::Ok;
    const bool flushed = file.flush();
    const QString fileError = file.errorString();
    const bool fileOk = file.error() == QFileDevice::NoError;
    if (!streamOk || !flushed || !fileOk) {
        file.cancelWriting();
        return fail(error, QString("Cannot finish flux output '%1': %2")
                          .arg(fileName, fileError));
    }
    if (!file.commit())
        return fail(error, QString("Cannot finish flux output '%1': %2")
                          .arg(fileName, file.errorString()));
    return true;
}
}
