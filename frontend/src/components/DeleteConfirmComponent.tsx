"use client";
import React from "react";
import type { PopconfirmProps } from "antd";
import { Button, message, Popconfirm } from "antd";

const defaultConfirm: PopconfirmProps["onConfirm"] = () => {
  message.success("Click on Yes");
};

const defaultCancel: PopconfirmProps["onCancel"] = () => {
  message.error("Click on No");
};

type DeleteConfirmComponentProps = {
  confirm?: PopconfirmProps["onConfirm"] | null;
  cancel?: PopconfirmProps["onCancel"] | null;
  label?: string;
  loading?: boolean;
};

const DeleteConfirmComponent: React.FC<DeleteConfirmComponentProps> = ({
  confirm,
  cancel,
  label = "删除",
  loading = false,
}) => (
  <Popconfirm
    title="删除确认"
    description="确定要删除吗?"
    onConfirm={confirm ? confirm : defaultConfirm}
    onCancel={cancel ? cancel : defaultCancel}
    okText="是"
    cancelText="否"
  >
    <Button danger loading={loading}>
      {label}
    </Button>
  </Popconfirm>
);

export default DeleteConfirmComponent;
