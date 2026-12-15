import * as React from "react";
import { cn } from "@/lib/utils";

export interface AccordionItemData {
  id: string;
  question: string;
  answer: string;
}

export function Accordion({
  items,
  className,
}: {
  items: AccordionItemData[];
  className?: string;
}) {
  const [openId, setOpenId] = React.useState<string | null>(items[0]?.id ?? null);

  return (
    <div className={cn("divide-y divide-border rounded-md border border-border bg-card", className)}>
      {items.map((item) => {
        const isOpen = openId === item.id;
        return (
          <div key={item.id}>
            <button
              type="button"
              aria-expanded={isOpen}
              aria-controls={`acc-panel-${item.id}`}
              id={`acc-btn-${item.id}`}
              onClick={() => setOpenId(isOpen ? null : item.id)}
              className="flex min-h-12 w-full items-center justify-between gap-3 px-4 py-3.5 text-left text-sm font-semibold text-foreground hover:bg-secondary/60 transition-colors"
            >
              <span>{item.question}</span>
              <span
                aria-hidden="true"
                className={cn(
                  "inline-flex h-6 w-6 shrink-0 items-center justify-center rounded-sm border border-border bg-secondary font-mono text-xs font-semibold text-foreground transition-transform",
                  isOpen && "bg-primary border-primary text-primary-foreground"
                )}
              >
                {isOpen ? "-" : "+"}
              </span>
            </button>
            {isOpen && (
              <div
                id={`acc-panel-${item.id}`}
                role="region"
                aria-labelledby={`acc-btn-${item.id}`}
                className="px-4 pb-4 text-sm leading-relaxed text-muted-foreground"
              >
                {item.answer}
              </div>
            )}
          </div>
        );
      })}
    </div>
  );
}
