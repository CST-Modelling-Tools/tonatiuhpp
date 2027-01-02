#pragma once

#include "kernel/TonatiuhKernel.h"
#include <QStringList>
#include <Inventor/fields/SoSubField.h>
#include <Inventor/fields/SoSField.h>


class FieldEditor;

class TONATIUH_KERNEL UserSField: public SoSField
{
    typedef SoSField inherited;

public:
    virtual ~UserSField() {}
    static void initClass(void);
    static SoType getClassTypeId(void);
    static void atexit_cleanup(void);

    virtual FieldEditor* getEditor() const = 0;

    QStringList GetNames() const {return m_dimensionsNames;}
    void SetNames(QStringList dimensionsNames) { m_dimensionsNames = dimensionsNames;}

private:
    QStringList m_dimensionsNames;
    FieldEditor* m_editor;
    static SoType classTypeId;
};
