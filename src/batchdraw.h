// The half of batch.h that talks to OpenGL. R(f) is the real function f.
#pragma once

namespace bat
{
    // passes on one setting, or the group it belongs to
    static void send(int f)
    {
        U v = real[f] = want[f];
        realknown |= 1u << f;
        switch (f)
        {
        case TEX:
            if (draw::runit != 1)
            {
                g_unit(0x84c0);
                draw::runit = 1;
            }
            R(glBindTexture)(GL_TEXTURE_2D, v);
            return;
        case ALPHA:
            lk_run(look::r_enable, GL_ALPHA_TEST | (v ? 0x80000000u : 0));
        case CULL:
        case POFF:
        case BLEND:
        {
            GLenum c = f == ALPHA ? GL_ALPHA_TEST : f == CULL ? GL_CULL_FACE : f == POFF ? GL_POLYGON_OFFSET_FILL : GL_BLEND;
            if (v)
                R(glEnable)(c);
            else
                R(glDisable)(c);
            return;
        }
        case RELIEF:
            if (draw::runit != draw::RELIEFUNIT + 1)
            {
                g_unit(0x84c0 + draw::RELIEFUNIT);
                draw::runit = draw::RELIEFUNIT + 1;
            }
            R(glBindTexture)(GL_TEXTURE_2D, v);
            return;
        case FACE:
            R(glCullFace)(v);
            return;
        case SHIN:
            R(glMaterialf)(GL_FRONT, GL_SHININESS, *reinterpret_cast<float*>(&v));
            return;
        case PF:
        case PU:
            real[PF] = want[PF];
            real[PU] = want[PU];
            realknown |= 3u << PF;
            R(glPolygonOffset)(*reinterpret_cast<float*>(&want[PF]), *reinterpret_cast<float*>(&want[PU]));
            return;
        }
        if (f < UNI)
        {
            memcpy(real + COL, want + COL, 16);
            realknown |= 15u << COL;
            float* c = reinterpret_cast<float*>(want) + COL;
            R(glColor4f)(c[0], c[1], c[2], c[3]);
        }
        else if (f < NRM)
        {
            (static_cast<void(__stdcall*)(int, int)>(g_real[F_glUniform1iARB] ? g_real[F_glUniform1iARB] : g_real[F_glUniform1i]))(
                f - UNI, static_cast<int>(v));
            if (draw::curp)
            {
                draw::curp->v[f - UNI] = static_cast<int>(v);
                draw::curp->set |= 1ull << (f - UNI);
            }
        }
        else
        {
            memcpy(real + NRM, want + NRM, 12);
            realknown |= 7u << NRM;
            float* c = reinterpret_cast<float*>(want) + NRM;
            R(glNormal3f)(c[0], c[1], c[2]);
        }
    }

    static void readbase()
    {
        R(glGetFloatv)(GL_MODELVIEW_MATRIX, base);
        baseknown = true;
        held();
    }

    static void sendsettings()
    {
        while (late)
        {
            DWORD f;
            _BitScanForward(&f, late);
            send(f);
            late &= ~(f == PF || f == PU ? 3u << PF : f >= COL && f < UNI ? 15u << COL : f >= NRM ? 7u << NRM : 1u << f);
        }
    }

    // passes on what the game has set so far; what waits goes on waiting
    static void sync()
    {
        sendsettings();
        if (!nops)
            return;
        for (int i = 0; i < nops; i++)
            if (!ops[i].push && !baseknown)
            {
                readbase();
                break;
            }
        for (int i = 0; i < nops; i++)
            if (ops[i].push)
            {
                R(glPushMatrix)();
                pushes++;
                moved[pushes] = moved[pushes - 1];
            }
            else
            {
                R(glMultMatrixf)(ops[i].m);
                moved[pushes] = true;
            }
        nops = 0;
    }

    // gets a bigger buffer, or starts the same one again
    static bool grow()
    {
        drawall();
        empty();
        nnewverts = nnewidx = 0;
        if (vcap == MOSTVERTS)
            return true;
        vcap = vcap ? MOSTVERTS : MOSTVERTS / 4;
        icap = vcap * 3;
        if (!vbo)
        {
            draw::p_Gen(1, &vbo);
            draw::p_Gen(1, &ibo);
        }
        draw::p_Bind(0x8892, vbo);
        draw::p_Data(0x8892, vcap * sizeof(Vert), nullptr, 0x88E4);
        draw::p_Bind(0x8892, ibo);
        draw::p_Data(0x8892, icap * 2, nullptr, 0x88E4);
        draw::p_Bind(0x8892, draw::arraybuf);
        return true;
    }

    // copies a shape, already transformed by m, for the big buffer. False: not in this picture
    static bool bake(Entry& e, const Shape& s, const float* m, bool identity)
    {
        if (s.nverts > budget || nnewidx + s.nidx > 400000 || !draw::pointers())
            return false;
        if (nverts + s.nverts > vcap || nidx + s.nidx > icap)
        {
            grow();
            return false;
        }
        budget -= s.nverts;
        Vert* o = newverts + nnewverts;
        if (identity)
            memcpy(o, s.v, s.nverts * sizeof(Vert));
        else
        {
            // c / d: the inverse transpose, for the normals
            double c[9], d = 0;
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                {
                    int a = (i + 1) % 3, b = (i + 2) % 3, x = (j + 1) % 3, y = (j + 2) % 3;
                    c[i * 3 + j] = static_cast<double>(m[a * 4 + x]) * m[b * 4 + y] - static_cast<double>(m[a * 4 + y]) * m[b * 4 + x];
                }
            for (int j = 0; j < 3; j++)
                d += m[j] * c[j];
            if (fabs(d) < 1e-12)
                return false;
            for (U k = 0; k < s.nverts; k++)
            {
                const Vert& v = s.v[k];
                o[k] = v;
                for (int j = 0; j < 3; j++)
                {
                    o[k].p[j] = static_cast<float>(static_cast<double>(v.p[0]) * m[j] + static_cast<double>(v.p[1]) * m[4 + j] +
                                                   static_cast<double>(v.p[2]) * m[8 + j] + m[12 + j]);
                    o[k].n[j] = static_cast<float>((v.n[0] * c[j] + v.n[1] * c[3 + j] + v.n[2] * c[6 + j]) / d);
                }
            }
        }
        memcpy(newidx + nnewidx, s.i, s.nidx * 2);
        e.base = nverts;
        e.first = nidx;
        e.n = s.nidx;
        nverts += s.nverts;
        nidx += s.nidx;
        nnewverts += s.nverts;
        nnewidx += s.nidx;
        cn.bakes++;
        return true;
    }

    // asks which arrays are on: the game may have switched them on before we were
    static void learn()
    {
        if (!draw::pointers())
            return;
        GLint u = 0x84c0;
        R(glGetIntegerv)(0x84E1, &u);
        client.on = (R(glIsEnabled)(GL_VERTEX_ARRAY) ? AV : 0) | (R(glIsEnabled)(GL_NORMAL_ARRAY) ? AN : 0) |
                    (R(glIsEnabled)(GL_COLOR_ARRAY) || R(glIsEnabled)(GL_INDEX_ARRAY) || R(glIsEnabled)(GL_EDGE_FLAG_ARRAY) ? 8 : 0);
        for (int i = 0; i < 8; i++)
        {
            draw::p_Client(0x84c0 + i);
            if (R(glIsEnabled)(GL_TEXTURE_COORD_ARRAY))
                client.on |= i ? 8 << i : AT;
        }
        draw::p_Client(u);
        client.unit = u - 0x84c0 & 7;
    }

    // cheap as long as rthread.h knows the answer
    static void askblend()
    {
        if (!(wantknown >> BLEND & 1))
        {
            want[BLEND] = real[BLEND] = R(glIsEnabled)(GL_BLEND);
            wantknown |= 1u << BLEND;
            realknown |= 1u << BLEND;
            late &= ~(1u << BLEND);
            curstate = -1;
            changes++;
        }
        if (dmask < 0)
        {
            GLint v = 0;
            R(glGetIntegerv)(GL_DEPTH_WRITEMASK, &v);
            dmask = v != 0;
        }
    }

    // asks whether the other units have a texture
    static void askunits()
    {
        U was = draw::runit;
        if (!was)
            return;
        for (int u = 1; u < 4; u++)
        {
            auto& known = draw::unitenabled[u][1];
            if (known.gen == draw::gen)
                continue;
            g_unit(0x84c0 + u);
            known.v = R(glIsEnabled)(GL_TEXTURE_2D);
            known.gen = draw::gen;
        }
        g_unit(0x84c0 - 1 + was);
    }

    static void apply(const State& s)
    {
        U todo = s.known & ((1u << NKEY) - 1);
        for (int f = 0; f < NKEY; f++)
            if (todo >> f & 1 && (!(realknown >> f & 1) || real[f] != s.v[f]))
            {
                int a = f, n = 1;
                if (f == PF || f == PU)
                    a = PF, n = 2;
                else if (f >= COL && f < UNI)
                    a = COL, n = 4;
                U keep[4];
                memcpy(keep, want + a, n * 4);
                memcpy(want + a, s.v + a, n * 4);
                send(f);
                memcpy(want + a, keep, n * 4);
            }
        if (look::models || look::ground || look::view)
            lk_run(look::r_before, s.list);
        if (realknown >> ALPHA & 1 && real[ALPHA] && realknown >> TEX & 1 && real[TEX] < 1 << 18 && look::many[real[TEX]] == look::PLAIN)
            lk_run(look::r_leafy, real[TEX]);
        cn.draws++;
    }

    static void setarrays(GLuint buffer)
    {
        const U stride = sizeof(Vert);
        draw::p_Bind(0x8892, buffer);
        R(glVertexPointer)(3, GL_FLOAT, stride, nullptr);
        R(glNormalPointer)(GL_FLOAT, stride, reinterpret_cast<void*>(offsetof(Vert, n)));
        R(glTexCoordPointer)(2, GL_FLOAT, stride, reinterpret_cast<void*>(offsetof(Vert, t)));
    }

    static void drawall()
    {
        if (!waiting())
            return;
        cn.breaks++;
        static int count[NSTATE];
        static U start[NSTATE], order[NSTATE];
        static GLsizei nindices[NITEM];
        static void* offsets[NITEM];
        static GLint bases[NITEM];
        static Vert sorted[(NITEM + 16) * 4];
        static_assert(NITEM >= NSTATE, "sizes");
        if (nnewverts)
        {
            draw::p_Bind(0x8892, vbo);
            draw::p_Sub(0x8892, (nverts - nnewverts) * sizeof(Vert), nnewverts * sizeof(Vert), newverts);
            draw::p_Bind(0x8892, ibo);
            draw::p_Sub(0x8892, (nidx - nnewidx) * 2, nnewidx * 2, newidx);
            draw::p_Bind(0x8892, draw::arraybuf);
            nnewverts = nnewidx = 0;
        }
        if (moved[pushes])
        {
            R(glPushMatrix)();
            R(glLoadMatrixf)(base);
        }
        R(glPushClientAttrib)(GL_CLIENT_VERTEX_ARRAY_BIT);
        arrays_off();
        R(glDisableClientState)(GL_COLOR_ARRAY);
        for (int u = 7; u >= 0; u--)
        {
            draw::p_Client(0x84c0 + u);
            if (u)
                R(glDisableClientState)(GL_TEXTURE_COORD_ARRAY);
            else
                R(glEnableClientState)(GL_TEXTURE_COORD_ARRAY);
        }
        R(glEnableClientState)(GL_VERTEX_ARRAY);
        R(glEnableClientState)(GL_NORMAL_ARRAY);
        // sorts by state, in the order they first came up: fills start and order, returns the number of states
        auto sort = [](U n, auto id)
        {
            U k = 0;
            for (U i = 0; i < n; i++)
                if (!count[id(i)]++)
                    order[k++] = id(i);
            U at = 0;
            for (U i = 0; i < k; i++)
            {
                start[order[i]] = at;
                at += count[order[i]];
                count[order[i]] = 0;
            }
            return k;
        };
        if (nitem)
        {
            U k = sort(nitem, [](U i) { return item[i].s; });
            setarrays(vbo);
            draw::p_Bind(0x8893, ibo);
            for (U i = 0; i < nitem; i++)
            {
                auto& a = item[i];
                U o = start[a.s] + count[a.s]++;
                nindices[o] = a.n;
                offsets[o] = reinterpret_cast<void*>(a.first * 2);
                bases[o] = a.base;
            }
            for (U i = 0; i < k; i++)
            {
                U s = order[i];
                apply(states[s]);
                draw::p_MDE(GL_TRIANGLES, nindices + start[s], GL_UNSIGNED_SHORT, offsets + start[s], count[s], bases + start[s]);
                count[s] = 0;
            }
            cn.lists += nitem;
        }
        if (nwall)
        {
            U k = sort(nwall, [](U i) { return walls[i]; });
            for (U i = 0; i < nwall; i++)
                memcpy(sorted + (start[walls[i]] + count[walls[i]]++) * 4, wall + i * 4, 4 * sizeof(Vert));
            if (!wvbo)
                draw::p_Gen(1, &wvbo);
            draw::p_Bind(0x8892, wvbo);
            draw::p_Data(0x8892, nwall * 4 * sizeof(Vert), sorted, 0x88E0);
            setarrays(wvbo);
            for (U i = 0; i < k; i++)
            {
                U s = order[i];
                apply(states[s]);
                R(glDrawArrays)(GL_QUADS, start[s] * 4, count[s] * 4);
                count[s] = 0;
            }
        }
        if (nsoft)
        {
            setarrays(vbo);
            draw::p_Bind(0x8893, ibo);
            for (U i = 0; i < nsoft;)
            {
                U j = i;
                for (; j < nsoft && soft[j].s == soft[i].s; j++)
                {
                    nindices[j] = soft[j].n;
                    offsets[j] = reinterpret_cast<void*>(soft[j].first * 2);
                    bases[j] = soft[j].base;
                }
                apply(states[soft[i].s]);
                draw::p_MDE(GL_TRIANGLES, nindices + i, GL_UNSIGNED_SHORT, offsets + i, j - i, bases + i);
                i = j;
            }
            cn.soft += nsoft;
        }
        R(glPopClientAttrib)();
        if (moved[pushes])
            R(glPopMatrix)();
        nitem = nsoft = nwall = 0;
        realknown &= ~(7u << NRM);
        late = 0;
        for (int f = 0; f < NF; f++)
            if (wantknown >> f & 1 && (!(realknown >> f & 1) || real[f] != want[f]))
                late |= 1u << f;
    }

    // draws all that waits and passes on everything held back
    static void flush()
    {
        if (!busy)
            return;
        cn.flushes++;
        drawall();
        sync();
        busy = false;
    }
}
