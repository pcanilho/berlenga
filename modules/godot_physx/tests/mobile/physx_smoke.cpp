// PhysX 5 CPU smoke test for Android/iOS cross builds: rigid bodies, cooking,
// articulation, CPU dispatcher threads, scene queries.
#include <PxPhysicsAPI.h>
#include <cstdio>
#include <cmath>
using namespace physx;
static PxDefaultAllocator gAlloc; static PxDefaultErrorCallback gErr;
int main() {
	PxFoundation *f = PxCreateFoundation(PX_PHYSICS_VERSION, gAlloc, gErr);
	PxPhysics *p = PxCreatePhysics(PX_PHYSICS_VERSION, *f, PxTolerancesScale(), true, nullptr);
	PxDefaultCpuDispatcher *disp = PxDefaultCpuDispatcherCreate(4);
	PxSceneDesc sd(p->getTolerancesScale());
	sd.gravity = PxVec3(0, -9.81f, 0); sd.cpuDispatcher = disp; sd.filterShader = PxDefaultSimulationFilterShader;
	sd.flags |= PxSceneFlag::eENABLE_PCM;
	PxScene *s = p->createScene(sd);
	PxMaterial *m = p->createMaterial(0.5f, 0.5f, 0.1f);
	s->addActor(*PxCreatePlane(*p, PxPlane(0, 1, 0, 0), *m));
	// Stack of 100 boxes.
	PxRigidDynamic *top = nullptr;
	for (int i = 0; i < 100; i++) {
		top = PxCreateDynamic(*p, PxTransform(PxVec3((i % 10) * 1.1f, 0.5f + (i / 10) * 1.01f, 0)), PxBoxGeometry(0.5f, 0.5f, 0.5f), *m, 10.0f);
		s->addActor(*top);
	}
	// Cooked convex hull.
	PxVec3 pts[8]; for (int i = 0; i < 8; i++) pts[i] = PxVec3(i & 1 ? 0.5f : -0.5f, i & 2 ? 0.5f : -0.5f, i & 4 ? 0.5f : -0.5f);
	PxConvexMeshDesc cd; cd.points.count = 8; cd.points.stride = sizeof(PxVec3); cd.points.data = pts; cd.flags = PxConvexFlag::eCOMPUTE_CONVEX;
	PxCookingParams cp(p->getTolerancesScale());
	PxConvexMesh *cm = PxCreateConvexMesh(cp, cd, p->getPhysicsInsertionCallback());
	PxRigidDynamic *hull = PxCreateDynamic(*p, PxTransform(PxVec3(-5, 3, 0)), PxConvexMeshGeometry(cm), *m, 10.0f);
	s->addActor(*hull);
	// Reduced-coordinate articulation pendulum (2 links).
	PxArticulationReducedCoordinate *art = p->createArticulationReducedCoordinate();
	art->setArticulationFlag(PxArticulationFlag::eFIX_BASE, true);
	PxArticulationLink *base = art->createLink(nullptr, PxTransform(PxVec3(0, 10, 5)));
	PxRigidActorExt::createExclusiveShape(*base, PxBoxGeometry(0.1f, 0.1f, 0.1f), *m);
	PxRigidBodyExt::updateMassAndInertia(*base, 1.0f);
	PxArticulationLink *arm = art->createLink(base, PxTransform(PxVec3(1, 10, 5)));
	PxRigidActorExt::createExclusiveShape(*arm, PxCapsuleGeometry(0.1f, 0.5f), *m);
	PxRigidBodyExt::updateMassAndInertia(*arm, 1.0f);
	PxArticulationJointReducedCoordinate *j = arm->getInboundJoint();
	j->setJointType(PxArticulationJointType::eREVOLUTE); j->setMotion(PxArticulationAxis::eSWING2, PxArticulationMotion::eFREE);
	j->setParentPose(PxTransform(PxVec3(0, 0, 0))); j->setChildPose(PxTransform(PxVec3(-1, 0, 0)));
	s->addArticulation(*art);
	for (int i = 0; i < 300; i++) { s->simulate(1.0f / 60.0f); s->fetchResults(true); }
	PxRaycastBuffer hit; bool h = s->raycast(PxVec3(-5, 10, 0), PxVec3(0, -1, 0), 20.0f, hit);
	printf("PhysX %d.%d.%d on %s\n", PX_PHYSICS_VERSION_MAJOR, PX_PHYSICS_VERSION_MINOR, PX_PHYSICS_VERSION_BUGFIX, PX_A64 ? "arm64" : "other");
	printf("top box y=%.3f sleeping=%d\n", top->getGlobalPose().p.y, (int)top->isSleeping());
	printf("hull y=%.3f (expect ~0.5)\n", hull->getGlobalPose().p.y);
	printf("arm link y=%.3f (expect < 10, swung down)\n", arm->getGlobalPose().p.y);
	printf("raycast hit=%d at y=%.3f\n", (int)h, h ? hit.block.position.y : -1.0f);
	bool ok = std::fabs(hull->getGlobalPose().p.y - 0.5f) < 0.05f && arm->getGlobalPose().p.y < 9.5f && h;
	s->release(); disp->release(); p->release(); f->release();
	printf(ok ? "SMOKE OK\n" : "SMOKE FAIL\n");
	return ok ? 0 : 1;
}
