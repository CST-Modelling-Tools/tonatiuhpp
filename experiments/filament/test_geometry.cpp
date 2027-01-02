#include "FieldGeometry.h"
#include <iostream>

namespace {
bool close(double a, double b) { return std::abs(a-b) < 1e-9; }
}

int main()
{
    for (int n : {1,7,1000,10000,70000,100000}) {
        const auto f = field::Field::grid(n);
        if (f.panels.size() != std::size_t(n)) return 1;
        for (int i = 0; i < n; ++i) {
            const auto& p = f.panels[i];
            if (!close(p.center.x,8*(i%f.columns-(f.columns-1)/2.0)) ||
                !close(p.center.y,2) ||
                !close(p.center.z,-8*(i/f.columns-(f.rows-1)/2.0)) ||
                !close(field::dot(p.normal(), p.tangent()),0) ||
                !close(field::dot(p.normal(), p.normal()),1) ||
                !close(p.tilt, 10+5*(i%5))) return 2;
        }
        for (std::size_t capacity : {1u,7u,32u,64u,256u}) {
            std::vector<int> seen(n);
            for (const auto& batch : f.batches(capacity)) {
                if (batch.empty() || batch.size()>capacity) return 3;
                for (auto i : batch) {
                    if (i >= seen.size() || ++seen[i]!=1) return 4;
                }
            }
            if (std::count(seen.begin(),seen.end(),1) != n) return 5;
        }
        for (int i : {0,n/2,n-1}) {
            const auto p = f.panels[i].center;
            if (field::pick(f,p+field::Vec{0,100,0},{0,-1,0}) != i) return 6;
        }
        if (field::pick(f,{f.span*2,100,f.span*2},{0,-1,0}) != -1) return 7;
    }
    const auto f = field::Field::fixture();
    const auto ground = field::projectShadow(f.panels[0],{0,-1,1},0);
    // H0 shadow center (0,0,0), and each ground corner at x=+/-3,z=+/-2.14.
    for (auto p : ground)
        if (!close(p.y,0) || !close(std::abs(p.x),3) || !close(std::abs(p.z),2.14))
            return 8;
    if (!close(field::fixtureOverlapArea(),19.68)) return 9;
    if (field::pick(f,{0,20,-3},{0,-1,0})!=0) return 10; // upper occludes lower
    if (field::pick(f,{10,20,-2},{0,-1,0})!=2) return 11;
    std::cout << "PASS: grid geometry, unique batching, nearest picks, and analytic shadows\n";
}
