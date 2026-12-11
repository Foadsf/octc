1;
% bughunt_s02 - break inside switch in a loop breaks the loop (S2);
% continue inside switch continues the loop. A break in a switch with
% no enclosing loop is a parse error in Octave, so it is not tested.
for i = 1:3
  switch i
    case 1
      disp(1)
      break
    case 2
      disp(2)
      break
    otherwise
      disp(3)
  end
end
disp("done")
for i = 1:3
  switch i
    case 2
      continue
  end
  disp(i)
end
disp("after")
