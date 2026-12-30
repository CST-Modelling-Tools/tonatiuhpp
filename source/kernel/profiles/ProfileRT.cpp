#include "ProfileRT.h"

SO_NODE_ABSTRACT_SOURCE(ProfileRT)


void ProfileRT::initClass()
{
    SO_NODE_INIT_ABSTRACT_CLASS(ProfileRT, TNode, "TNode");
}

vec2d ProfileRT::getAbsMin(const Box2D& b)
{
    return ProfileGeometry::getAbsMin(b);
}

vec2d ProfileRT::getAbsMax(const Box2D& b)
{
    return ProfileGeometry::getAbsMax(b);
}
