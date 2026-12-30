#include "ProfileRegular.h"

#include "libraries/math/gcf.h"


SO_NODE_SOURCE(ProfileRegular)

void ProfileRegular::initClass()
{
     SO_NODE_INIT_CLASS(ProfileRegular, ProfileRT, "Profile");
}

ProfileRegular::ProfileRegular()
{
    SO_NODE_CONSTRUCTOR(ProfileRegular);
    SO_NODE_ADD_FIELD( r, (1.) );
    SO_NODE_ADD_FIELD( n, (6) );
}

Box2D ProfileRegular::getBox() const
{
    return RegularProfileGeometry(r.getValue(), n.getValue()).getBox();
}

void ProfileRegular::setBox(const Box2D& box)
{
    vec2d hs = vec2d::max(box.min().abs(), box.max().abs());
    r = hs.min();
}

bool ProfileRegular::isInside(double u, double v) const
{
    return RegularProfileGeometry(r.getValue(), n.getValue()).isInside(u, v);
}

QVector<vec2d> ProfileRegular::makeMesh(QSize& dims) const
{
    int nV = n.getValue();
    double phiStep = gcf::TwoPi/nV;
    const int iMax = nV + 1;
//    int jMax = std::max(dims.width(), dims.height());
    int jMax = dims.width();
    dims = QSize(iMax, jMax);

    QVector<vec2d> ans;
    double u0 = phiStep/2. + 90.*gcf::degree;
    double rStep = r.getValue()/(jMax - 1);
    for (int i = 0; i <= iMax; ++i) {
        double u = i*phiStep - u0;
        vec2d rho(cos(u), sin(u));
        for (int j = 0; j < jMax; ++j) {
            double v = j*rStep;
            ans << v*rho;
        }
    }
    return ans;
}

std::unique_ptr<const ProfileGeometry> ProfileRegular::prepareProfile() const
{
    return std::make_unique<RegularProfileGeometry>(r.getValue(), n.getValue());
}
