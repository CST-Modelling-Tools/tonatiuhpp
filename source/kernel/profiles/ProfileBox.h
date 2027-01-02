#pragma once

#include "kernel/profiles/ProfileRT.h"


class TONATIUH_KERNEL ProfileBox: public ProfileRT
{
    SO_NODE_HEADER(ProfileBox);

public:
    static void initClass();
    ProfileBox();

    TSFDoubleUnit uSize;
    TSFDoubleUnit vSize;

    std::unique_ptr<const ProfileGeometry> prepareProfile() const override;
    Box2D getBox() const;
    void setBox(const Box2D& box);

    bool isInside(double u, double v) const;
    QVector<vec2d> makeMesh(QSize& dims) const;

    NAME_ICON_FUNCTIONS("Box", ":/profiles/ProfileBox.png")
};
