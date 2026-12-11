classdef tf
  % TF  Continuous-time (or discrete-time) SISO/MIMO rational transfer function.
  properties
    num
    den
    Ts = 0
  end

  methods
    function obj = tf (varargin)
      if (nargin == 0)
        obj.num = {[0]};
        obj.den = {[1]};
        obj.Ts = 0;
        return;
      end
      if (nargin == 1)
        a = varargin{1};
        if (isa (a, 'tf'))
          obj.num = a.num;
          obj.den = a.den;
          obj.Ts = a.Ts;
          return;
        elseif (ischar (a))
          if (strcmp (a, 's'))
            obj.num = {[1, 0]};
            obj.den = {[1]};
            obj.Ts = 0;
            return;
          elseif (strcmp (a, 'z'))
            obj.num = {[1, 0]};
            obj.den = {[1]};
            obj.Ts = -1;
            return;
          else
            error ('tf: unknown variable ''%s''', a);
          end
        elseif (isnumeric (a))
          [r, c] = size (a);
          obj.num = cell (r, c);
          obj.den = cell (r, c);
          for i = 1:r
            for j = 1:c
              obj.num{i, j} = double (a(i, j));
              obj.den{i, j} = 1;
            end
          end
          obj.Ts = 0;
          return;
        end
      end
      n_arg = varargin{1};
      d_arg = varargin{2};
      ts = 0;
      if (nargin >= 3 && isnumeric (varargin{3}))
        ts = double (varargin{3});
      end
      if (iscell (n_arg) && iscell (d_arg))
        [r, c] = size (n_arg);
        obj.num = cell (r, c);
        obj.den = cell (r, c);
        for i = 1:r
          for j = 1:c
            [nn, dd] = __tf_norm (double (n_arg{i, j}(:).'), double (d_arg{i, j}(:).'));
            obj.num{i, j} = nn;
            obj.den{i, j} = dd;
          end
        end
      else
        [nn, dd] = __tf_norm (double (n_arg(:).'), double (d_arg(:).'));
        obj.num = {nn};
        obj.den = {dd};
      end
      obj.Ts = ts;
    end

    function varargout = size (obj, dim)
      [r, c] = size (obj.num);
      if (nargin >= 2)
        if (dim == 1)
          varargout = {r};
        elseif (dim == 2)
          varargout = {c};
        else
          varargout = {1};
        end
      elseif (nargout <= 1)
        varargout = {[r, c]};
      else
        varargout = cell (1, nargout);
        varargout{1} = r;
        varargout{2} = c;
        for k = 3:nargout
          varargout{k} = 1;
        end
      end
    end

    function y = uplus (a)
      y = a;
    end

    function y = uminus (a)
      [r, c] = size (a.num);
      nn = cell (r, c);
      for i = 1:r
        for j = 1:c
          nn{i, j} = -a.num{i, j};
        end
      end
      y = tf (nn, a.den, a.Ts);
    end

    function y = plus (a, b)
      a = __tf_promote (a);
      b = __tf_promote (b);
      [ra, ca] = size (a.num);
      [rb, cb] = size (b.num);
      r = max (ra, rb);
      c = max (ca, cb);
      nn = cell (r, c);
      dd = cell (r, c);
      for i = 1:r
        for j = 1:c
          ia = min (i, ra); ja = min (j, ca);
          ib = min (i, rb); jb = min (j, cb);
          [nn{i, j}, dd{i, j}] = __tf_add (a.num{ia, ja}, a.den{ia, ja}, b.num{ib, jb}, b.den{ib, jb});
        end
      end
      y = tf (nn, dd, a.Ts);
    end

    function y = minus (a, b)
      y = plus (a, uminus (__tf_promote (b)));
    end

    function y = mtimes (a, b)
      a = __tf_promote (a);
      b = __tf_promote (b);
      [ra, ca] = size (a.num);
      [rb, cb] = size (b.num);
      if (ra == 1 && ca == 1)
        nn = cell (rb, cb); dd = cell (rb, cb);
        for i = 1:rb
          for j = 1:cb
            [nn{i, j}, dd{i, j}] = __tf_mul (a.num{1, 1}, a.den{1, 1}, b.num{i, j}, b.den{i, j});
          end
        end
        y = tf (nn, dd, a.Ts);
        return;
      end
      if (rb == 1 && cb == 1)
        nn = cell (ra, ca); dd = cell (ra, ca);
        for i = 1:ra
          for j = 1:ca
            [nn{i, j}, dd{i, j}] = __tf_mul (a.num{i, j}, a.den{i, j}, b.num{1, 1}, b.den{1, 1});
          end
        end
        y = tf (nn, dd, a.Ts);
        return;
      end
      if (ca ~= rb)
        error ('tf: nonconformant matrix multiply (%dx%d * %dx%d)', ra, ca, rb, cb);
      end
      nn = cell (ra, cb); dd = cell (ra, cb);
      for i = 1:ra
        for j = 1:cb
          sn = 0; sd = 1;
          for k = 1:ca
            [pn, pd] = __tf_mul (a.num{i, k}, a.den{i, k}, b.num{k, j}, b.den{k, j});
            [sn, sd] = __tf_add (sn, sd, pn, pd);
          end
          nn{i, j} = sn; dd{i, j} = sd;
        end
      end
      y = tf (nn, dd, a.Ts);
    end

    function y = times (a, b)
      a = __tf_promote (a);
      b = __tf_promote (b);
      [ra, ca] = size (a.num);
      [rb, cb] = size (b.num);
      r = max (ra, rb); c = max (ca, cb);
      nn = cell (r, c); dd = cell (r, c);
      for i = 1:r
        for j = 1:c
          [nn{i, j}, dd{i, j}] = __tf_mul (a.num{min(i,ra), min(j,ca)}, a.den{min(i,ra), min(j,ca)}, ...
                                           b.num{min(i,rb), min(j,cb)}, b.den{min(i,rb), min(j,cb)});
        end
      end
      y = tf (nn, dd, a.Ts);
    end

    function y = mrdivide (a, b)
      a = __tf_promote (a);
      b = __tf_promote (b);
      [rb, cb] = size (b.num);
      if (rb == 1 && cb == 1)
        [ra, ca] = size (a.num);
        nn = cell (ra, ca); dd = cell (ra, ca);
        for i = 1:ra
          for j = 1:ca
            [nn{i, j}, dd{i, j}] = __tf_div (a.num{i, j}, a.den{i, j}, b.num{1, 1}, b.den{1, 1});
          end
        end
        y = tf (nn, dd, a.Ts);
      else
        y = mtimes (a, inv (b));
      end
    end

    function y = rdivide (a, b)
      y = mrdivide (a, b);
    end

    function y = mpower (a, k)
      k = double (k);
      if (~isscalar (k) || k ~= floor (k))
        error ('tf: exponent must be an integer');
      end
      [r, c] = size (a.num);
      if (r ~= c)
        error ('tf: mpower requires a square transfer matrix');
      end
      if (k == 0)
        y = tf (eye (r));
        return;
      end
      base = a;
      if (k < 0)
        base = inv (a);
        k = -k;
      end
      y = base;
      for m = 2:k
        y = mtimes (y, base);
      end
    end

    function y = horzcat (varargin)
      nn = {};
      dd = {};
      ts = 0;
      for k = 1:nargin
        t = __tf_promote (varargin{k});
        ts = t.Ts;
        nn = [nn, t.num];
        dd = [dd, t.den];
      end
      y = tf (nn, dd, ts);
    end

    function y = vertcat (varargin)
      nn = {};
      dd = {};
      ts = 0;
      for k = 1:nargin
        t = __tf_promote (varargin{k});
        ts = t.Ts;
        nn = [nn; t.num];
        dd = [dd; t.den];
      end
      y = tf (nn, dd, ts);
    end

    function y = inv (a)
      % Exact rational matrix inverse via Gauss-Jordan elimination over Q(s).
      [n, m] = size (a.num);
      if (n ~= m)
        error ('tf: inv requires a square transfer matrix');
      end
      An = a.num;
      Ad = a.den;
      Bn = cell (n, n);
      Bd = cell (n, n);
      for i = 1:n
        for j = 1:n
          Bn{i, j} = double (i == j);
          Bd{i, j} = 1;
        end
      end

      for col = 1:n
        % Find nonzero pivot in column >= col (prefer lowest degree nonzero entry)
        piv = 0;
        best_deg = Inf;
        for r = col:n
          if (~__tf_iszero (An{r, col}))
            deg = numel (An{r, col}) + numel (Ad{r, col});
            if (deg < best_deg)
              best_deg = deg;
              piv = r;
            end
          end
        end
        if (piv == 0)
          error ('tf: transfer matrix is singular');
        end
        if (piv ~= col)
          for j = 1:n
            tn = An{col, j}; td = Ad{col, j};
            An{col, j} = An{piv, j}; Ad{col, j} = Ad{piv, j};
            An{piv, j} = tn; Ad{piv, j} = td;
            tn = Bn{col, j}; td = Bd{col, j};
            Bn{col, j} = Bn{piv, j}; Bd{col, j} = Bd{piv, j};
            Bn{piv, j} = tn; Bd{piv, j} = td;
          end
        end

        pn = An{col, col};
        pd = Ad{col, col};
        for j = col:n
          [An{col, j}, Ad{col, j}] = __tf_div (An{col, j}, Ad{col, j}, pn, pd);
        end
        for j = 1:n
          [Bn{col, j}, Bd{col, j}] = __tf_div (Bn{col, j}, Bd{col, j}, pn, pd);
        end

        for r = 1:n
          if (r == col || __tf_iszero (An{r, col}))
            continue;
          end
          fn = An{r, col};
          fd = Ad{r, col};
          An{r, col} = 0; Ad{r, col} = 1;
          for j = (col + 1):n
            if (~__tf_iszero (An{col, j}))
              [mn, md] = __tf_mul (fn, fd, An{col, j}, Ad{col, j});
              [An{r, j}, Ad{r, j}] = __tf_add (An{r, j}, Ad{r, j}, -mn, md);
            end
          end
          for j = 1:n
            if (~__tf_iszero (Bn{col, j}))
              [mn, md] = __tf_mul (fn, fd, Bn{col, j}, Bd{col, j});
              [Bn{r, j}, Bd{r, j}] = __tf_add (Bn{r, j}, Bd{r, j}, -mn, md);
            end
          end
        end
      end
      y = tf (Bn, Bd, a.Ts);
    end

    function y = subsref (obj, s)
      if (numel (s) >= 1 && strcmp (s(1).type, '()'))
        subs = s(1).subs;
        nn = obj.num(subs{:});
        dd = obj.den(subs{:});
        y = tf (nn, dd, obj.Ts);
        if (numel (s) > 1)
          y = subsref (y, s(2:end));
        end
        return;
      end
      error ('tf: unsupported indexing type %s', s(1).type);
    end
  end
end

function t = __tf_promote (x)
  if (isa (x, 'tf'))
    t = x;
  else
    t = tf (x);
  end
end

function z = __tf_iszero (p)
  z = isempty (p) || all (p == 0);
end

function p = __tf_trim (p)
  p = double (p(:).');
  if (isempty (p))
    p = 0;
    return;
  end
  idx = find (p ~= 0, 1, 'first');
  if (isempty (idx))
    p = 0;
  else
    p = p(idx:end);
  end
end

function [n, d] = __tf_norm (n, d)
  n = __tf_trim (n);
  d = __tf_trim (d);
  if (__tf_iszero (d))
    error ('tf: zero denominator polynomial');
  end
  if (__tf_iszero (n))
    n = 0;
    d = 1;
    return;
  end
  % Cancel exact common factors of s (trailing zeros)
  while (numel (n) > 1 && numel (d) > 1 && n(end) == 0 && d(end) == 0)
    n = n(1:end-1);
    d = d(1:end-1);
  end
  % Scale both polynomials by max(abs(d)) to prevent overflow/underflow without
  % dividing by a tiny high-order coefficient (e.g. tau ~ 1e-7).
  sc = max (abs (d));
  if (sc > 0 && isfinite (sc))
    n = n / sc;
    d = d / sc;
  end
  if (d(1) < 0)
    n = -n;
    d = -d;
  end
end

function [n, d] = __tf_cancel (n, d, tol)
  if (numel (n) <= 1 || numel (d) <= 1)
    return;
  end
  z = roots (n);
  p = roots (d);
  if (isempty (z) || isempty (p))
    return;
  end
  gain = n(1) / d(1);
  z_keep = true (size (z));
  p_keep = true (size (p));
  canceled = false;
  for i = 1:numel (z)
    if (~z_keep(i)), continue; end
    best_j = 0;
    best_err = Inf;
    for j = 1:numel (p)
      if (~p_keep(j)), continue; end
      sc = max (1.0, max (abs (z(i)), abs (p(j))));
      err = abs (z(i) - p(j)) / sc;
      if (err < tol && err < best_err)
        best_err = err;
        best_j = j;
      end
    end
    if (best_j > 0)
      z_keep(i) = false;
      p_keep(best_j) = false;
      canceled = true;
    end
  end
  if (canceled)
    n = real (gain * poly (z(z_keep)));
    d = real (poly (p(p_keep)));
    n = __tf_trim (n);
    d = __tf_trim (d);
    if (~__tf_iszero (d))
      lead = d(1);
      n = n / lead;
      d = d / lead;
    end
  end
end

function p = __tf_poly_add (a, b)
  na = numel (a); nb = numel (b);
  m = max (na, nb);
  p = zeros (1, m);
  p((m - na + 1):m) = p((m - na + 1):m) + a;
  p((m - nb + 1):m) = p((m - nb + 1):m) + b;
  p = __tf_trim (p);
end

function [n, d] = __tf_add (n1, d1, n2, d2)
  if (__tf_iszero (n1))
    [n, d] = __tf_norm (n2, d2);
    return;
  end
  if (__tf_iszero (n2))
    [n, d] = __tf_norm (n1, d1);
    return;
  end
  if (numel (d1) == numel (d2) && max (abs (d1 - d2)) <= 1e-13 * max (1, max (abs (d1))))
    [n, d] = __tf_norm (__tf_poly_add (n1, n2), d1);
  else
    [n, d] = __tf_norm (__tf_poly_add (conv (n1, d2), conv (n2, d1)), conv (d1, d2));
  end
end

function [n, d] = __tf_mul (n1, d1, n2, d2)
  if (__tf_iszero (n1) || __tf_iszero (n2))
    n = 0; d = 1;
    return;
  end
  [n, d] = __tf_norm (conv (n1, n2), conv (d1, d2));
end

function [n, d] = __tf_div (n1, d1, n2, d2)
  if (__tf_iszero (n2))
    error ('tf: division by zero transfer function');
  end
  if (__tf_iszero (n1))
    n = 0; d = 1;
    return;
  end
  [n, d] = __tf_norm (conv (n1, d2), conv (d1, n2));
end
