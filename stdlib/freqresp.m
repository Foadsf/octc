function H = freqresp (sys, w)
  % FREQRESP  Evaluate frequency response H(j*w) of a transfer function at frequencies w (rad/s).
  %   Returns a (p x m x numel(w)) complex array matching MATLAB / Octave control.
  if (~isa (sys, 'tf'))
    sys = tf (sys);
  end
  w = double (w(:));
  nw = numel (w);
  [p, m] = size (sys.num);
  if (sys.Ts == 0)
    s = 1i * w;
  else
    ts = sys.Ts;
    if (ts < 0), ts = 1; end
    s = exp (1i * w * ts);
  end
  H = complex (zeros (p, m, nw));
  for i = 1:p
    for j = 1:m
      nv = polyval (sys.num{i, j}, s);
      dv = polyval (sys.den{i, j}, s);
      H(i, j, :) = reshape (nv ./ dv, [1, 1, nw]);
    end
  end
end
