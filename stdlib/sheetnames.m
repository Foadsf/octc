function names = sheetnames (filename)
  % SHEETNAMES  Return sheet names of an Excel (.xlsx) workbook as a cell column vector.
  if (nargin < 1 || ~ischar (filename))
    error ('sheetnames: expected a filename string');
  end
  [~, sh] = __octc_xlsx_read__ (filename, '__NAMES_ONLY__');
  names = sh(:);
end
