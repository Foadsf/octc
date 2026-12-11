function sysr = minreal (sys, tol)
  % MINREAL  Minimal realization / pole-zero cancellation for transfer functions.
  if (nargin < 2 || isempty (tol))
    tol = sqrt (eps);
  end
  if (~isa (sys, 'tf'))
    sysr = sys;
    return;
  end
  [r, c] = size (sys.num);
  nn = cell (r, c);
  dd = cell (r, c);
  for i = 1:r
    for j = 1:c
      n = double (sys.num{i, j}(:).');
      d = double (sys.den{i, j}(:).');
      if (numel (n) <= 1 || numel (d) <= 1 || all (n == 0))
        nn{i, j} = n;
        dd{i, j} = d;
        continue;
      end
      % Frequency-scale s = sc * u before calling roots() so polynomials spanning
      % many orders of magnitude stay well-conditioned.
      dn = numel (n) - 1;
      ddg = numel (d) - 1;
      n_nz = n(n ~= 0);
      d_nz = d(d ~= 0);
      sc = 1.0;
      if (numel (d_nz) >= 2 && ddg > 0)
        sc = (abs (d_nz(end)) / abs (d_nz(1)))^(1 / ddg);
        if (~isfinite (sc) || sc <= 0), sc = 1.0; end
      end
      n_sc = n .* (sc.^(dn:-1:0));
      d_sc = d .* (sc.^(ddg:-1:0));
      % Normalize scaled polynomials
      n_sc = n_sc / max (abs (n_sc));
      d_sc = d_sc / max (abs (d_sc));
      % Guard: only cancel roots if both polynomials reconstruct accurately
      z_u = roots (n_sc);
      p_u = roots (d_sc);
      zk = true (size (z_u));
      pk = true (size (p_u));
      canceled = false;
      for a = 1:numel (z_u)
        if (~zk(a)), continue; end
        bj = 0;
        be = Inf;
        for b = 1:numel (p_u)
          if (~pk(b)), continue; end
          ref = max (1.0, max (abs (z_u(a)), abs (p_u(b))));
          err = abs (z_u(a) - p_u(b)) / ref;
          if (err < tol && err < be)
            be = err;
            bj = b;
          end
        end
        if (bj > 0)
          zk(a) = false;
          pk(bj) = false;
          canceled = true;
        end
      end
      if (canceled)
        z_keep = z_u(zk);
        p_keep = p_u(pk);
        % Reconstruct in scaled u, then unscale back to s, verifying frequency-response fidelity
        pn_u = real (poly (z_keep));
        pd_u = real (poly (p_keep));
        % Match gain at a safe probe point s_probe = 1i * sc
        s_p = 1i * sc;
        u_p = 1i;
        orig_v = polyval (n, s_p) / polyval (d, s_p);
        new_v = polyval (pn_u, u_p) / polyval (pd_u, u_p);
        if (isfinite (orig_v) && isfinite (new_v) && abs (new_v) > 0)
          g = real (orig_v / new_v);
          kn = numel (pn_u) - 1;
          kd = numel (pd_u) - 1;
          n_cand = g * pn_u .* (sc.^(-(kn:-1:0)));
          d_cand = pd_u .* (sc.^(-(kd:-1:0)));
          % Verify fidelity at 3 decade probes before committing cancellation
          ok = true;
          for f_m = [0.01, 1.0, 100.0]
            sp = 1i * sc * f_m;
            v0 = polyval (n, sp) / polyval (d, sp);
            v1 = polyval (n_cand, sp) / polyval (d_cand, sp);
            if (~isfinite (v1) || (isfinite (v0) && abs (v1 - v0) > 1e-3 * max (1e-12, abs (v0))))
              ok = false;
              break;
            end
          end
          if (ok)
            nn{i, j} = n_cand;
            dd{i, j} = d_cand;
            continue;
          end
        end
      end
      nn{i, j} = n;
      dd{i, j} = d;
    end
  end
  sysr = tf (nn, dd, sys.Ts);
end
