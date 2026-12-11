function [f, xi, u] = ksdensity (x, varargin)
  % KSDENSITY  Kernel smoothing function estimate for univariate data.
  %   [f, xi, u] = ksdensity(x)
  %   [f, xi, u] = ksdensity(x, pts)
  %   [f, xi, u] = ksdensity(..., 'Bandwidth', bw, 'Kernel', k, 'Function', fn, 'NumPoints', npts)
  if (nargin < 1)
    error ('ksdensity: expected at least 1 input');
  end
  x = double (x(:));
  x = x(isfinite (x));
  n = numel (x);
  if (n == 0)
    error ('ksdensity: X must contain at least one finite value');
  end

  pts = [];
  arg0 = 1;
  if (~isempty (varargin) && isnumeric (varargin{1}))
    pts = double (varargin{1});
    arg0 = 2;
  end

  bw = [];
  kernel = 'normal';
  ftype = 'pdf';
  npts = 100;
  for k = arg0:2:numel (varargin)
    if (k + 1 > numel (varargin)), break; end
    nm = lower (varargin{k});
    val = varargin{k + 1};
    if (strcmp (nm, 'bandwidth') || strcmp (nm, 'width'))
      bw = double (val);
    elseif (strcmp (nm, 'kernel'))
      kernel = lower (val);
    elseif (strcmp (nm, 'function'))
      ftype = lower (val);
    elseif (strcmp (nm, 'numpoints') || strcmp (nm, 'npoints'))
      npts = double (val);
    end
  end

  % Silverman / MATLAB default bandwidth
  if (isempty (bw))
    xs = sort (x);
    if (n > 1)
      q25 = xs(max (1, round (0.25 * n)));
      q75 = xs(min (n, round (0.75 * n)));
      iqr_s = (q75 - q25) / 1.349;
      sd = std (x);
      if (iqr_s > 0 && sd > 0)
        sig = min (sd, iqr_s);
      elseif (sd > 0)
        sig = sd;
      elseif (iqr_s > 0)
        sig = iqr_s;
      else
        sig = 1.0;
      end
    else
      sig = 1.0;
    end
    bw = sig * (4 / (3 * n))^(1 / 5);
    if (bw <= 0 || ~isfinite (bw))
      bw = 1.0;
    end
  end
  u = bw;

  if (isempty (pts))
    xmin = min (x);
    xmax = max (x);
    xi = linspace (xmin - 3 * bw, xmax + 3 * bw, npts);
    pts_shape = size (xi);
  else
    pts_shape = size (pts);
    xi = pts;
  end
  xq = double (xi(:));
  m = numel (xq);

  % Fast linear binning on a fine grid when n is large (standard Wand & Jones KDE acceleration)
  if (n > 512)
    xmin = min (min (x), min (xq)) - 4 * bw;
    xmax = max (max (x), max (xq)) + 4 * bw;
    ng = max (512, min (4096, ceil ((xmax - xmin) / (bw * 0.05))));
    gx = linspace (xmin, xmax, ng).';
    dx = (xmax - xmin) / (ng - 1);
    % Linearly bin data onto gx
    pos = (x - xmin) / dx + 1;
    i0 = floor (pos);
    i0 = min (max (i0, 1), ng - 1);
    frac = pos - i0;
    w0 = accumarray (i0, 1 - frac, [ng, 1]);
    w1 = accumarray (i0 + 1, frac, [ng, 1]);
    w = (w0 + w1) / n;
    % Evaluate kernel on grid via FFT convolution for pdf, then interpolate onto xq
    half_k = min (ng - 1, ceil (5 * bw / dx));
    kt = ((-half_k):half_k).' * dx / bw;
    kv = __ks_kernel (kt, kernel) / bw;
    nfft = 2^nextpow2 (ng + numel (kv) - 1);
    fg_full = real (ifft (fft (w, nfft) .* fft (kv, nfft)));
    fg = fg_full((half_k + 1):(half_k + ng));
    fg = max (fg, 0);
    if (strcmp (ftype, 'cdf') || strcmp (ftype, 'survivor') || strcmp (ftype, 'cumhazard'))
      cg = cumtrapz (gx, fg);
      if (cg(end) > 0), cg = cg / cg(end); end
      fq = interp1 (gx, cg, xq, 'linear', 0);
      fq(xq > xmax) = 1;
      fq(xq < xmin) = 0;
      if (strcmp (ftype, 'survivor'))
        fq = 1 - fq;
      elseif (strcmp (ftype, 'cumhazard'))
        fq = -log (max (1 - fq, realmin));
      end
    else
      fq = interp1 (gx, fg, xq, 'linear', 0);
    end
  else
    % Exact direct evaluation for small/medium n
    fq = zeros (m, 1);
    if (strcmp (ftype, 'cdf') || strcmp (ftype, 'survivor') || strcmp (ftype, 'cumhazard'))
      for i = 1:m
        z = (xq(i) - x) / bw;
        fq(i) = mean (__ks_kernel_cdf (z, kernel));
      end
      if (strcmp (ftype, 'survivor'))
        fq = 1 - fq;
      elseif (strcmp (ftype, 'cumhazard'))
        fq = -log (max (1 - fq, realmin));
      end
    else
      for i = 1:m
        z = (xq(i) - x) / bw;
        fq(i) = mean (__ks_kernel (z, kernel)) / bw;
      end
    end
  end

  f = reshape (fq, pts_shape);
  xi = reshape (xq, pts_shape);
end

function y = __ks_kernel (z, kernel)
  if (strcmp (kernel, 'box') || strcmp (kernel, 'uniform'))
    s = sqrt (3);
    y = double (abs (z) <= s) / (2 * s);
  elseif (strcmp (kernel, 'triangle'))
    s = sqrt (6);
    y = max (0, 1 - abs (z) / s) / s;
  elseif (strcmp (kernel, 'epanechnikov'))
    s = sqrt (5);
    u = z / s;
    y = max (0, 0.75 * (1 - u.^2)) / s;
  else
    y = exp (-0.5 * z.^2) / sqrt (2 * pi);
  end
end

function y = __ks_kernel_cdf (z, kernel)
  if (strcmp (kernel, 'box') || strcmp (kernel, 'uniform'))
    s = sqrt (3);
    y = min (max ((z + s) / (2 * s), 0), 1);
  elseif (strcmp (kernel, 'epanechnikov'))
    s = sqrt (5);
    u = min (max (z / s, -1), 1);
    y = 0.5 + 0.75 * u - 0.25 * u.^3;
  else
    y = 0.5 * (1 + erf (z / sqrt (2)));
  end
end
