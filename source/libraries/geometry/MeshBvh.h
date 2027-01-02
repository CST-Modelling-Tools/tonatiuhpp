#pragma once

#include <vector>

#include "MeshTriangle.h"



class MeshBvhNode
{
public:
    MeshBvhNode();
    ~MeshBvhNode();

    void setBox(const Box3D& bbox) {m_box = bbox;}
    Box3D box() const {return m_box;}

    void makeLeaf(uint index, uint size);
    bool isLeaf() const {return m_isLeaf;}
    int index() const {return m_index;}
    int triangles() const {return m_size;}

    void setNodeLeft(MeshBvhNode* node) {m_nodeLeft = node;}
    MeshBvhNode* nodeLeft() const {return m_nodeLeft;}
    void setNodeRight(MeshBvhNode* node) {m_nodeRight = node;}
    MeshBvhNode* nodeRight() const {return m_nodeRight;}

private:
    Box3D m_box;
    bool m_isLeaf; // end of tree, contains the starting index and size for triangles
    int m_index;
    int m_size;

    MeshBvhNode* m_nodeLeft;
    MeshBvhNode* m_nodeRight;
};



class MeshBvh
{
public:
    MeshBvh(std::vector<MeshTriangle*>* triangles, int leafSize = 1);
    ~MeshBvh();

    Box3D box() const;
    bool intersect(const Ray& ray, double* tHit, DifferentialGeometry* dg) const;
    bool intersect(MeshBvhNode* node, const Ray& ray, double *tHit, DifferentialGeometry* dg) const;

private:
    void build(int left_index, int right_index, MeshBvhNode* parent, int depth);
    void sortTrinagles(int indexStart, int indexEnd, int dimension);

    std::vector<MeshTriangle*>* m_triangles;
    int m_leafSize;
    int m_nNodes;
    int m_nLeafs;
    MeshBvhNode* m_nodeRoot;
};
