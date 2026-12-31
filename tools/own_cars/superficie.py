"""Ayudas de Blender para la gente: pasar mallas de ida y vuelta, soldar y reducir."""
import math
import numpy as np
import bpy, bmesh
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.geometry import delaunay_2d_cdt
from forma import unit, V


def malla_de(ob):
    """(puntos, normales, caras) de un objeto con sus modificadores"""
    dg = bpy.context.evaluated_depsgraph_get(); e = ob.evaluated_get(dg); m = e.to_mesh(); n = len(m.vertices); P = np.empty(n * 3, "f4"); N = np.empty(n * 3, "f4"); m.vertices.foreach_get("co", P); m.vertices.foreach_get("normal", N); m.calc_loop_triangles()
    T = np.empty(len(m.loop_triangles) * 3, "i4"); m.loop_triangles.foreach_get("vertices", T); e.to_mesh_clear(); return P.reshape(-1, 3).astype(float), N.reshape(-1, 3).astype(float), T.reshape(-1, 3)


def objeto(P, caras, nombre="tmp"):
    me = bpy.data.meshes.new(nombre); me.from_pydata([tuple(p) for p in np.asarray(P, float)], [], [tuple(int(i) for i in c) for c in caras]); ob = bpy.data.objects.new(nombre, me); bpy.context.scene.collection.objects.link(ob); return ob


def borra(ob): d = ob.data; bpy.data.objects.remove(ob); bpy.data.meshes.remove(d)


def bordes(T):
    """las aristas de un solo triangulo, en su sentido"""
    e = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]); k = np.sort(e, 1); _, i, n = np.unique(k, axis=0, return_inverse=True, return_counts=True); return e[n[i.ravel()] == 1]


def suelda(P, T, d=1e-4): q, i = np.unique(np.round(P / d).astype(np.int64), axis=0, return_inverse=True)[:2]; i = i.ravel(); Q = np.zeros((len(q), 3)); Q[i] = P; T = i[T]; return Q, T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 2] != T[:, 0])]


def achata(P, T, n):
    """el modificador Decimate hasta n triangulos"""
    if len(T) <= n: return P, T
    ob = objeto(P, T); m = ob.modifiers.new("d", "DECIMATE"); m.ratio = n / len(T); a, _, t = malla_de(ob); borra(ob); return a, t


_blandos = {}
