function [s, t] = lib_nest_two_out(x)
  base = x;
  function [p, q] = pq(k)
    p = base + k;
    q = base - k;
  end
  [s, t] = pq(3);
end

