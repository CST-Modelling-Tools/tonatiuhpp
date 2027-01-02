#pragma once

// Existing random stream contract, independent of authored scene nodes.
class Random
{
public:
    virtual ~Random() = default;
    virtual double RandomDouble() = 0;
};
