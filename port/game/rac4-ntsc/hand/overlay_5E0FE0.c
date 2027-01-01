/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The place and axes of one joint of an object in the world. The matching C returns the matrix by value; its
 * callers pass the result's place themselves ($a0), so the port's C takes it as the first parameter. */
Matrix *func_L00_005E0FE0(Matrix *out, Moby *self, s32 joint) {
    Matrix m;

    set_rows(&m, self->matrix, self->position);
    multiply(out, &((Matrix *)self->joint_matrices)[joint], &m);
    return out;
}
