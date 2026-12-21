function r = %sci_feedback(a, b)
  // a /. b: a closed by the feedback gain b
  if typeof(a) == "state-space" then a = ss2tf(a); end
  if typeof(b) == "state-space" then b = ss2tf(b); end
  if size(a, "*") == 1 & size(b, "*") == 1 then
    r = a / (1 + b * a);
  else
    r = a * inv(eye(size(b, 1), size(a, 2)) + b * a);
  end
endfunction
