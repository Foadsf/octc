function tf = compare_versions (v1, v2, op)
  % compare version strings "1.2.3" (a trailing non-numeric part compares by character codes)
  if (nargin != 3)
    print_usage ();
  end
  if (! (ischar (v1) && ischar (v2)))
    error ("compare_versions: version numbers V1 and V2 must be strings");
  elseif (rows (v1) != 1 || rows (v2) != 1)
    error ("compare_versions: version numbers V1 and V2 must be a single row");
  end
  if (! ischar (op))
    error ("compare_versions: OPERATOR must be a string");
  elseif (numel (op) > 2)
    error ("compare_versions: OPERATOR must be 1 or 2 characters long");
  end
  [n1, c1] = split_version (v1);
  [n2, c2] = split_version (v2);
  if (isempty (n1) && isempty (c1))
    error ("compare_versions: version string V1 is not valid: %s", v1);
  elseif (isempty (n2) && isempty (c2))
    error ("compare_versions: version string V2 is not valid: %s", v2);
  end
  len = max ([numel(n1), numel(n2)]);
  n1(end+1:len) = 0;
  n2(end+1:len) = 0;
  len = max ([numel(c1), numel(c2)]);
  c1(end+1:len) = "\0";
  c2(end+1:len) = "\0";
  eq_op = any (op == "=");
  not_op = any (op == "!" | op == "~");
  lt_op = any (op == "<");
  gt_op = any (op == ">");
  if (gt_op && lt_op)
    error ("compare_versions: OPERATOR cannot contain both greater and less than symbols");
  elseif ((gt_op || lt_op) && not_op)
    error ("compare_versions: OPERATOR cannot contain not and greater than or less than symbols");
  elseif (strcmp (op, "="))
    error ('compare_versions: equality OPERATOR is "==", not "="');
  elseif (! (eq_op || not_op || lt_op || gt_op))
    error ("compare_versions: no valid OPERATOR specified");
  end
  d = [n1(:) - n2(:); double(c1(:)) - double(c2(:))];
  if (lt_op)
    d = -d;
  end
  k = find (d, 1);
  if (isempty (k))
    tf = eq_op;
  elseif (lt_op || gt_op)
    tf = d(k) > 0;
  else
    tf = false;
  end
  if (not_op)
    tf = ! tf;
  end
end

function [n, c] = split_version (v)
  k = find (! (isdigit (v) | v == "."), 1);
  if (isempty (k))
    c = "";
    num = v;
  else
    c = v(k:end);
    num = v(1:k-1);
  end
  n = str2double (ostrsplit (num, ".")');
  if (all (isnan (n)))
    n = [];
  end
end
