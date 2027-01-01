/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The turn that points an object at its target or, without one, at the goal of its part; in every other state the
 * turn it has. The matching C returns the angles by value; func_L01_00501B38, which it ends in, takes their
 * place first, so this does too. */
Angles *func_L01_00501C98(Angles *out, Moby *moby, f32 *factor) {
    MountedGunVars *vars = moby->pvar;
    vu0_q *part = func_0047BBD8(vars->mount);

    if (moby->behavior == 3 && (moby->state == 8 || moby->state == 9)) {
        vu0_q goal, way;
        f32 pitch, yaw;

        goal = vars->target ? vars->target->pos : *part;
        way = vu0_sub_xyz(goal, vars->driver->place(vars->mount));
        pitch = -func_004539F0(length_xy(way), vec_z(way));
        yaw = func_004539F0(vec_x(way), vec_y(way));
        out->f[0] = 0.0f;
        out->f[1] = pitch;
        out->f[2] = yaw;
        out->f[3] = 0.0f;
        return out;
    }
    ((Angles *(*)(Angles *, Moby *, f32 *))func_L01_00501B38)(out, moby, factor);
    return out;
}
