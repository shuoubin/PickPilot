import React, { useCallback } from "react";
import { App, Tooltip } from "antd";

export type IdHintField = "site_id" | "server_id" | "workstation_id";

interface IdHintCellProps {
  children: React.ReactNode;
  field: IdHintField;
  value?: string;
}

/** 悬停展示本列对应 ID，点击仅复制该 ID 值 */
const IdHintCell: React.FC<IdHintCellProps> = ({ children, field, value }) => {
  const { message } = App.useApp();
  const hint = value ? `${field}: ${value}` : "";

  const handleCopy = useCallback(() => {
    if (!value) {
      return;
    }
    void navigator.clipboard.writeText(value).then(
      () => message.success("已复制"),
      () => message.error("复制失败"),
    );
  }, [value, message]);

  const handleClick = useCallback(
    (event: React.MouseEvent) => {
      event.stopPropagation();
      handleCopy();
    },
    [handleCopy],
  );

  const handleKeyDown = useCallback(
    (event: React.KeyboardEvent) => {
      if (event.key === "Enter" || event.key === " ") {
        event.preventDefault();
        event.stopPropagation();
        handleCopy();
      }
    },
    [handleCopy],
  );

  if (!hint) {
    return <>{children}</>;
  }

  return (
    <Tooltip
      title={
        <>
          <div>{hint}</div>
          <div style={{ marginTop: 4, opacity: 0.75 }}>点击复制</div>
        </>
      }
    >
      <span
        onClick={handleClick}
        onKeyDown={handleKeyDown}
        role="button"
        tabIndex={0}
        style={{ cursor: "copy" }}
      >
        {children}
      </span>
    </Tooltip>
  );
};

export default IdHintCell;
