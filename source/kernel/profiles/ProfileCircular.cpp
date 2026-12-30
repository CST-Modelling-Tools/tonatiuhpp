#include "ProfileCircular.h"

#include "libraries/math/gcf.h"


SO_NODE_SOURCE(ProfileCircular)

void ProfileCircular::initClass()
{
     SO_NODE_INIT_CLASS(ProfileCircular, ProfileRT, "Profile");
}

ProfileCircular::ProfileCircular()
{
    SO_NODE_CONSTRUCTOR(ProfileCircular);
    isBuiltIn = TRUE;
    SO_NODE_ADD_FIELD( rMin, (0.) );
    SO_NODE_ADD_FIELD( rMax, (1.) );

    phiMin.set("-180d");
    phiMin.setContainer(this);
    fieldData->addField(this, "phiMin", &phiMin);

    phiMax.set("180d");
    phiMax.setContainer(this);
    fieldData->addField(this, "phiMax", &phiMax);

//    SO_NODE_ADD_FIELD( phiMin, ("-180d) );
//    SO_NODE_ADD_FIELD( phiMax, ("180d") );
}

Box2D ProfileCircular::getBox() const
{
    return CircularProfileGeometry(rMin.getValue(), rMax.getValue(), phiMin.getValue(), phiMax.getValue()).getBox();
}

void ProfileCircular::setBox(const Box2D& box)
{
    vec2d hs = vec2d::max(box.min().abs(), box.max().abs());
    rMin = 0.;
    rMax = hs.min();
    phiMin.set("-180d");
    phiMax.set("180d");
}

bool ProfileCircular::isInside(double u, double v) const
{
    return CircularProfileGeometry(rMin.getValue(), rMax.getValue(), phiMin.getValue(), phiMax.getValue()).isInside(u, v);
}

QVector<vec2d> ProfileCircular::makeMesh(QSize& dims) const
{
    double s = (phiMax.getValue() - phiMin.getValue())/(2*gcf::pi);
    int iMax = 1 + ceil(48*s);
//    int jMax = std::max(dims.width(), dims.height());//?
    int jMax = dims.width();
    dims = QSize(iMax, jMax);

    QVector<vec2d> ans;
    for (int i = 0; i < iMax; ++i) {
        double u = gcf::lerp(phiMin.getValue(), phiMax.getValue(), i/double(iMax - 1));
        vec2d rho(cos(u), sin(u));
        for (int j = 0; j < jMax; ++j) {
            double v = gcf::lerp(rMin.getValue(), rMax.getValue(), j/double(jMax - 1));
            ans << v*rho;
        }
    }
    return ans;
}

std::unique_ptr<const ProfileGeometry> ProfileCircular::prepareProfile() const
{
    return std::make_unique<CircularProfileGeometry>(rMin.getValue(), rMax.getValue(), phiMin.getValue(), phiMax.getValue());
}
