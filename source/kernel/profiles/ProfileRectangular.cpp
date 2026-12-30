#include "ProfileRectangular.h"

#include "libraries/math/gcf.h"


SO_NODE_SOURCE(ProfileRectangular)

void ProfileRectangular::initClass()
{
     SO_NODE_INIT_CLASS(ProfileRectangular, ProfileRT, "Profile");
}

ProfileRectangular::ProfileRectangular()
{
    SO_NODE_CONSTRUCTOR(ProfileRectangular);
    isBuiltIn = TRUE;
    SO_NODE_ADD_FIELD( uMin, (-0.5) ); // todo use vec2
    SO_NODE_ADD_FIELD( uMax, (0.5) );
    SO_NODE_ADD_FIELD( vMin, (-0.5) );
    SO_NODE_ADD_FIELD( vMax, (0.5) );
}

Box2D ProfileRectangular::getBox() const
{
    return RectangularProfileGeometry(uMin.getValue(), uMax.getValue(), vMin.getValue(), vMax.getValue()).getBox();
}

void ProfileRectangular::setBox(const Box2D& box)
{
    uMin = box.min().x;
    vMin = box.min().y;
    uMax = box.max().x;
    vMax = box.max().y;
}

bool ProfileRectangular::isInside(double u, double v) const
{
    return RectangularProfileGeometry(uMin.getValue(), uMax.getValue(), vMin.getValue(), vMax.getValue()).isInside(u, v);
}

QVector<vec2d> ProfileRectangular::makeMesh(QSize& dims) const
{
    const int iMax = dims.width();
    const int jMax = dims.height();

    QVector<vec2d> ans;
    for (int i = 0; i < iMax; ++i) {
        double u = gcf::lerp(uMin.getValue(), uMax.getValue(), i/double(iMax - 1));
        for (int j = 0; j < jMax; ++j) {
            double v = gcf::lerp(vMin.getValue(), vMax.getValue(), j/double(jMax - 1));
            ans << vec2d(u, v);
        }
    }
    return ans;
}

std::unique_ptr<const ProfileGeometry> ProfileRectangular::prepareProfile() const
{
    return std::make_unique<RectangularProfileGeometry>(uMin.getValue(), uMax.getValue(), vMin.getValue(), vMax.getValue());
}
