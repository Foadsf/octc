function out = lib_nest_apply_nested(vals)
  scale = 10;
  function y = f(x)
    y = x * scale;
  end
  out = cellfun(@f, num2cell(vals));
  scale = 100;
  out(end+1) = f(1);
  g = @(z) f(z) + 1;
  out(end+1) = g(2);
end

